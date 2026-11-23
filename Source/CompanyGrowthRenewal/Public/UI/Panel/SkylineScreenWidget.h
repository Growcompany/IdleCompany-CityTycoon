#pragma once

#include "CoreMinimal.h"
#include "CommonActivatableWidget.h"
#include "GameplayTagContainer.h"
#include "Math/RandomStream.h"
#include "Data/SideSkylineTypes.h"
#include "Data/SkylineLobbyView.h"
#include "Data/SkylinePlayback.h"
#include "Data/SkylineResultView.h"
#include "UI/Element/Common/CountdownText.h"
#include "SkylineScreenWidget.generated.h"

class ASkylineGameMode;
class UAudioComponent;
class USoundBase;
class UBorder;
class UButtonWidget;
class UCommonButtonBase;
class UCommonButtonGroupBase;
class UCommonTextBlock;
class UCostActionButtonWidget;
class UHorizontalBox;
class UImage;
class UProgressBar;
class USideContentSubsystem;
class USkylineAceCardWidget;
class USkylineLogRowWidget;
class USkylineTowerTabWidget;
class UTrainingRewardChipWidget;
class UTexture2D;
class USkylineGateNodeWidget;
class UVerticalBox;
class UWidgetSwitcher;
class UWrapBox;

/**
 * 스카이라인 전용 풀스크린 화면 (WBP: UI_SkylineScreen). SkylineMap 에서 UIManager 가 이것 하나만 띄우고, 나가기 = MainMap_City 전환.
 * SceneSwitcher 0 = 로비 · 1 = 등반 · 2 = 결과. 3D 빌딩은 ASkylineGameMode 가 소유하고 여기서는 탭 선택을 알린다.
 * 로비 값은 FSkylineLobbyView 하나로 받는다 — 판정은 USideContentSubsystem 의 것이고 화면은 그리기만 한다.
 * 등반은 Climb 1회가 판정·저장까지 끝낸 결과를 FSkylinePlayback 으로 층마다 재생한다. 새 기록은 재생·결과가 보여 주기 전까지 로비에 드러내지 않는다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API USkylineScreenWidget : public UCommonActivatableWidget
{
	GENERATED_BODY()

public:
	USkylineScreenWidget();

	/** 로비에 보일 탑을 바꾼다(탭 하이라이트·판정·3D 빌딩·마지막 탑 저장까지). 보이지 않는 탑이면 무시. */
	UFUNCTION(BlueprintCallable, Category = "Skyline")
	void SelectTower(FName TowerKey);

	UWidget* GetChallengeButtonWidget() const;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual bool NativeOnHandleBackAction() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	// ── 골격 ──
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidgetSwitcher> SceneSwitcher = nullptr;

	/** 뒤로 = 도시로 나가기. 결과 화면에서는 로비로 돌아온다. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonButtonBase> BackButton = nullptr;

	// ── 상단 입장권 칩 ──
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> EntryText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> EntryTimerText = nullptr;

	// ── 왼쪽 탑 레일 ──
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UVerticalBox> TowerTabBox = nullptr;

	// ── 가운데: 층수 · 다음 관문 · 사다리 · CTA ──
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> CounterCaptionText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> CounterFloorText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> CounterMaxText = nullptr;

	/** 「초기화까지 3일 4시간」 — 3D 위에 떠 있는 글자(외곽선 + 그림자). 값은 시계, 문구는 FSkylineLobbyView::MakeWeeklyResetText. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> WeeklyResetText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> GateCard = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> GateFloorText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> GateRewardWell = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UImage> GateRewardIcon = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> GateRewardText = nullptr;

	/** 관문 노드가 위(높은 층)에서 아래로 쌓이는 칸. 노드는 런타임 생성(DT 의 보스 층 수만큼). */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UVerticalBox> LadderNodeBox = nullptr;

	/** 트랙 = [위 반 칸 · 막대 · 아래 반 칸]. 반 칸 비율은 노드 수가 정한다. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UVerticalBox> LadderTrackBox = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UProgressBar> LadderFill = nullptr;

	/** 현재 위치 핀 = [위 여백 · 핀 · 아래 여백]. 여백 비율로 핀 높이를 정한다(지오메트리 불필요). */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UVerticalBox> LadderPinBox = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> LadderPin = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> LadderPinText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonButtonBase> RewardsButton = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCostActionButtonWidget> ChallengeButton = nullptr;

	// ── 오른쪽 에이스 판 ── 머리·부제·팀 합계 문구는 업종 탑(에이스)과 콜라보 타워(빌딩)가 달라 C++ 이 매번 쓴다
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> AceTitle = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> AceCountText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UVerticalBox> AceListBox = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> TeamSub = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> TeamPowerText = nullptr;

	/** 판정 띠의 판·아이콘 — 0 = 돌파 가능 · 1 = 조건에 따라 · 2 = 막힘(ESkylineLobbyVerdict 순서). */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidgetSwitcher> VerdictPlateSwitcher = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidgetSwitcher> VerdictIconSwitcher = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> VerdictTitleText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> VerdictSubText = nullptr;

	// ── 등반: 가운데 위 층수 · 기록 띠 ──
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> ClimbFloorRow = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> ClimbFloorText = nullptr;

	/** 0 = 최고 기록(다크 판) · 1 = 신기록(금색 판). 판·글자 모두 WBP 가 각각 저작. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidgetSwitcher> RecordSwitcher = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> RecordBestText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> RecordGainText = nullptr;

	// ── 등반: 왼쪽 입주사 판 ──
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> TenantFloorText = nullptr;

	/** 일반 층 로고 웰 — 면 색 = DT_SkylineTenant.LogoColor. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UBorder> TenantLogoWell = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> TenantLogoText = nullptr;

	/** 보스 층 로고(금색 판 + 왕관) — 보스 이름은 한글이라 Bungee 글자 대신 그림. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> TenantBossLogo = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> TenantNameText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> TenantSubText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> TenantRequirementText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UImage> ConditionIcon = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> ConditionBossIcon = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> ConditionText = nullptr;

	/** "랜덤" 표식 — 조건이 있는 층에만. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> ConditionDiceChip = nullptr;

	// ── 등반: 오른쪽 돌파 기록 ──
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UVerticalBox> LogListBox = nullptr;

	// ── 등반: 파워 대결 막대 ──
	/** 실패 때 흔들리는 묶음(팀 파워 · 막대 · 요구). */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> ClashRow = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> ClashPowerText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> ClashRequirementText = nullptr;

	/** [채움 · 남은 칸] 두 칸 — 채움 비율 = 칸 가중치(지오메트리 불필요, 로비 사다리와 같은 방식). */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UHorizontalBox> MeterFillRow = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> MeterFillOk = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> MeterFillFail = nullptr;

	/** [앞 칸 · 요구 표시선 · 뒤 칸] 세 칸. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UHorizontalBox> MeterMarkerRow = nullptr;

	// ── 등반: 에이스 카드 줄 · 버튼 · 보스 띠 ──
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UHorizontalBox> AceStripBox = nullptr;

	/** 보스 층에 화면 밖(오른쪽)에서 밀려 들어오는 전폭 띠. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> BossBand = nullptr;

	/** 「N층 랜드마크」 큰 제목. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> BossBandTitle = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> BossFloorText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> BossNameText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> BossRequirementText = nullptr;

	// ── 결과 카드 ──
	/** 결과 판 전체 — 등장 때 아래에서 올라온다(그리기 위치만). */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> ResultCard = nullptr;

	/** 0 = 금색 신기록 띠 · 1 = 회색 띠(기록 못 넘음 · 0층). 띠마다 판·아이콘·글자를 WBP 가 따로 저작. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidgetSwitcher> ResultBandSwitcher = nullptr;

	/** 신기록 리본(띠 0) — 결과 판이 다 올라온 뒤 왼쪽 화면 밖에서 밀려 들어온다(그리기 위치만). */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> ResultRecordRibbon = nullptr;

	/** 리본 「신기록 달성 · N개 층 돌파」 의 N 만(Bungee) — 앞뒤 문구는 WBP 정적 글자. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> ResultRecordCountText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> ResultBandGrayText = nullptr;

	/** "37F →" — 한 층도 못 올랐으면 접고 도착 층만 보인다. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidget> ResultFromGroup = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> ResultFromText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> ResultToText = nullptr;

	/** 0 = 멈춘 층 요구 · 부족분 두 웰 · 1 = 정상 정복(최고 층 도달). */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWidgetSwitcher> ResultStopSwitcher = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> ResultStopLabelText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> ResultStopReqText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> ResultPowerLabelText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> ResultShortText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> ResultSummitText = nullptr;

	/** 첫 돌파 보상 칸(SkylineRewardTile)을 런타임에 채운다 — 줄 바꿈·가운데 정렬은 WBP. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UWrapBox> ResultRewardBox = nullptr;

	/** 새로 받은 보상이 없을 때(0층 등) 보상 칸 대신. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> ResultNoRewardText = nullptr;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UCommonButtonBase> ResultConfirmButton = nullptr;

	/** 도전하기 가격 칸의 입장권 그림 — 상단 칩과 같은 텍스처를 WBP 기본값으로 둔다. */
	UPROPERTY(EditAnywhere, Category = "Skyline")
	TSoftObjectPtr<UTexture2D> EntryTicketIcon;

	/** 에이스 행들이 나눠 쓰는 세로 예산(판정 띠가 두 줄일 때 기준). 행 높이 = min(최대, 예산 ÷ 행 수). */
	UPROPERTY(EditAnywhere, Category = "Skyline")
	float AceListBudget = 720.f;

	UPROPERTY(EditAnywhere, Category = "Skyline")
	float AceRowMaxHeight = 210.f;

	/** 동적 행이라 WBP 슬롯이 없다 — 행 간격은 코드가 가질 수밖에 없다. */
	UPROPERTY(EditAnywhere, Category = "Skyline")
	float AceRowGap = 12.f;

	UPROPERTY(EditAnywhere, Category = "Skyline")
	float TowerTabGap = 16.f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Climb")
	float AceCardGap = 18.f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Climb")
	float LogRowGap = 10.f;

	/** 시안 = 최근 7줄. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb")
	int32 LogRowsMax = 7;

	/** 실패 층에서 빨간 막대·흔들림을 보여 주고 결과로 넘어가기까지(초). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb")
	float FailHoldSeconds = 1.4f;

	// 모션 길이 — UI 애니 0.3초 이내 · 0.5초 초과 금지(UI_VFX_SOURCEBOOK §2.5). 값 출처 = 승인 시안 B(SkylineClimbJuice_2026-10-27)
	/** 층수 쾅: 위에서 가속 낙하(70%) → 세로 0.9 눌림 → 1.0. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb")
	float CounterPopSeconds = 0.26f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Climb")
	float CounterDropHeight = 260.f;

	/** 막대 채움 — 살짝 넘쳤다 맞음(cubic-bezier(.3,1.7,.5,1)). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb")
	float MeterSeconds = 0.2f;

	/** 기록 칩 툭: 위 14 → 0. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb")
	float RecordBumpSeconds = 0.22f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Climb")
	float RecordBumpOffset = 14.f;

	/** 랜드마크 돌파: 띠가 왼쪽으로 빠르게 퇴장 + 화면 흔들림(약 10). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb")
	float BossBandExitSeconds = 0.22f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Climb")
	float ScreenShakeSeconds = 0.26f;

	// 화면 불꽃(B) — 큰 층수 아래에서 위로 부채꼴, 0.54초 안에 끝
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Sparks")
	int32 ScreenSparkCount = 22;

	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Sparks")
	int32 LandmarkScreenSparkCount = 46;

	/** 속도 × (0.5~1.5), 가로는 × 0.9. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Sparks")
	float ScreenSparkSpeed = 600.f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Sparks")
	float LandmarkScreenSparkSpeed = 900.f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Sparks")
	float ScreenSparkGravity = 1500.f;

	/** 출발점 가로 흩뿌림 폭. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Sparks")
	float ScreenSparkSpread = 260.f;

	/** #FFE39A(선형) — 60% 금색, 나머지 흰색. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Sparks")
	FLinearColor ScreenSparkGold = FLinearColor(1.f, 0.7681f, 0.3231f, 1.f);

	// 소리 — 기존 뽑기 상자 효과음 재사용(톡·퐁·탁), 돌파 순간에만
	/** 연속 돌파 1회당 톡 피치 증가(시안 720Hz + 16Hz/회). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Sound")
	float ClearPitchStep = 0.0222f;

	/** 톡 피치 상한(시안 1250 / 720Hz). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Sound")
	float ClearPitchMax = 1.736f;

	/** B 의 「퐁」 겹침 = 착지음을 작게. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Climb Sound")
	float ClearPopVolume = 0.35f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Climb")
	float BossBandSeconds = 0.3f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Climb")
	float ShakeSeconds = 0.45f;

	/** 결과 판이 아래에서 올라오는 거리·시간(0.94 → 1.0 스케일과 함께, 1.0 을 넘지 않는다). */
	UPROPERTY(EditAnywhere, Category = "Skyline|Result")
	float ResultEnterOffset = 80.f;

	UPROPERTY(EditAnywhere, Category = "Skyline|Result")
	float ResultEnterSeconds = 0.3f;

	/** 신기록 리본이 밀려 들어오는 시간(승인 시안 0.42초) — 결과 판 등장이 끝난 뒤 시작한다. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Result")
	float RecordRibbonSeconds = 0.42f;

	/** 가장 넓은 19.5:9(가상 폭 3120)에서도 리본 오른쪽 끝(화면 가운데 + 564)이 화면 밖에서 출발하는 거리. */
	UPROPERTY(EditAnywhere, Category = "Skyline|Result")
	float RecordRibbonOffset = 2400.f;

private:
	enum class EScene : uint8 { Lobby = 0, Climb = 1, Result = 2 };

	USideContentSubsystem* GetSide() const;

	void BuildTowerTabs();
	void ClearTowerTabs();
	void RefreshTowerTabs();

	void RefreshAll();
	void RefreshEntryChip();
	void RefreshWeeklyReset();
	void RefreshLobby();
	void RefreshCounterAndGate(const FSkylineLobbyView& View);
	void RefreshLadder(const FSkylineLobbyView& View);
	void RefreshAces(const FSkylineLobbyView& View);
	void RefreshVerdict(const FSkylineLobbyView& View);
	void ShowTowerInWorld(bool bForce);

	UFUNCTION()
	void HandleTowerSelectionChanged(UCommonButtonBase* AssociatedButton, int32 ButtonIndex);

	void HandleChallenge();
	void HandleRewards();
	void HandleBack();
	void HandleResultConfirm();
	void HandleSideContentChanged();
	/** 탑을 못 찾았을 때 — WBP 샘플 글자가 남지 않게 로비를 빈 상태로. */
	void ClearLobbyForMissingTower();

	/** 첫 입장 1회 안내(PanelIntro "SkylineLobby") — 맵 전환 와이프 중엔 PlayIntro 가 거절하므로 재시도한다. */
	void TryPlayLobbyIntro();
	FTimerHandle LobbyIntroTimer;
	TWeakObjectPtr<class UPanelIntroOverlayWidget> LobbyIntroOverlay;

	void ShowScene(EScene Scene);
	EScene GetActiveScene() const;
	ASkylineGameMode* GetSkylineGameMode() const;

	// ── 등반 재생 ──
	enum class EClimbPhase : uint8 { Idle, Work, Slam, FailHold };

	void BeginPlayback(bool bAutoRun);
	void ResetClimbScene();
	void BuildAceStrip();
	void StartNextBeat();
	void PresentBeat(int32 Index, bool bInstant);
	void ResolveBeat(int32 Index, bool bInstant);
	void FinishPlayback();
	void SkipPlayback();
	void ShowResult();
	void FillResultRewards(const FSkylineResultView& View);
	void UpdateResultEnter(float DeltaSeconds);
	void UpdateRecordRibbon(float DeltaSeconds);
	void HandleAppBackground();

	void PushLog(const FSkylineFloorBeat& Beat, bool bInstant);
	void SetMeter(float FillAlpha, float MarkerAlpha, bool bInstant);
	void ApplyMeterFill(float Alpha);
	void SetBossBand(bool bIn, bool bInstant);
	void UpdateClimbAnimations(float DeltaSeconds);
	FText GetFloorName(const FSkylineFloorBeat& Beat) const;

	/** 돌파 순간 연출 묶음(3D·화면 불꽃·띠 퇴장·흔들림·소리) — 실제 재생과 검수 명령이 같은 길을 탄다. */
	void PlayClearJuice(const FSkylineFloorBeat& Beat);
	/** 건너뛰기·중단 — 화면 불꽃·흔들림·소리·3D 연출을 즉시 정리. */
	void CutClimbJuice();
	void SpawnScreenSparks(bool bLandmark);
	void UpdateScreenSparks(float DeltaSeconds);
	void PlayClimbSound(const FGameplayTag& Tag, float VolumeScale, float PitchScale);
	void StopClimbSounds();

#if !UE_BUILD_SHIPPING
	/** 캡처 검수 전용(FSkylineClimbPreviewAccess) — Climb 없이 합성 결과의 BeatIndex 층을 멈춘 채 그린다. */
	void PreviewBeatForCapture(const FSkylineRunResult& Result, int32 BeatIndex, bool bResolve);
	/** 결과 카드 검수 — 합성 결과를 Climb 없이 결과 장면에 세운다(세이브 무변경, 빌딩 불은 도달 층). */
	void PreviewResultForCapture(const FSkylineRunResult& Result, int32 BestBefore);
#endif
	friend struct FSkylineClimbPreviewAccess;

	/** 보이는 탑 — 이번 빌드에 없는 산업 탑(IsIndustryAvailable=false)은 뺀다. 순서 = DT SortOrder. */
	TArray<FName> GetVisibleTowers() const;

	FName SelectedTower;

	UPROPERTY(Transient)
	TObjectPtr<UCommonButtonGroupBase> TowerGroup = nullptr;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USkylineTowerTabWidget>> TowerTabs;

	/** 등반 1회의 전부. 결과 화면은 이 값만 읽는다. */
	UPROPERTY(Transient)
	FSkylineRunResult RunResult;

	/** Climb 직전 최고 층 — 결과 띠의 신기록 판단. */
	int32 ResultBestBefore = 0;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTrainingRewardChipWidget>> RewardTiles;

	/** 사다리 관문 노드 — 관문 수가 같으면 다시 만들지 않고 상태만 바꾼다(위가 높은 층 순서). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USkylineGateNodeWidget>> LadderNodes;

	/** 도전 버튼 가격 칸 입장권 그림 — 첫 갱신에 한 번만 불러 버튼에 넣는다. */
	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> CachedEntryTicketIcon = nullptr;

	float ResultEnterAlpha = 1.f;

	/** 결과를 띄운 뒤 흐른 시간 — 음수 = 리본 등장 없음(신기록 아님 · 끝남). */
	float RecordRibbonElapsed = -1.f;

	FCountdownTicker EntryCountdown;
	FCountdownTicker WeeklyResetCountdown;

	bool bSyncingTabSelection = false;

	FSkylinePlayback Playback;

	/** 기존 박자표 그대로(스펙 §1 — 느려지면 안 된다). */
	FSkylineBeatTuning BeatTuning;

	EClimbPhase ClimbPhase = EClimbPhase::Idle;
	float PhaseSecondsLeft = 0.f;
	bool bPlaybackActive = false;

	/** Climb 호출 중·로비가 아닐 때 온 갱신은 미뤄 둔다 — 새 최고 층은 재생·결과가 먼저 보여 준다. 로비로 돌아올 때 bLobbyDirty 면 다시 그린다. */
	bool bClimbInFlight = false;
	bool bLobbyDirty = false;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USkylineAceCardWidget>> AceCards;

	/** AceCards[i] 가 보여 주는 RunResult.Aces 인덱스(빈 슬롯은 카드를 만들지 않는다). */
	TArray<int32> AceCardSource;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USkylineLogRowWidget>> LogRows;

	struct FLogEntry
	{
		int32 Floor = 0;
		FText Label;
		bool bBoss = false;
	};
	TArray<FLogEntry> LogEntries;

	float CounterPopAlpha = 1.f;
	float MeterFrom = 0.f;
	float MeterTo = 0.f;
	float MeterAlpha = 1.f;
	float BossAlpha = 0.f;
	float BossTarget = 0.f;
	float ShakeElapsed = -1.f;
	float RecordBumpElapsed = -1.f;
	float BossExitElapsed = -1.f;
	float ScreenShakeElapsed = -1.f;
	/** 이번 재생의 연속 돌파 수 — 톡 피치를 조금씩 올린다. */
	int32 ClearStreak = 0;

	struct FScreenSpark
	{
		FVector2D Pos = FVector2D::ZeroVector;
		FVector2D Vel = FVector2D::ZeroVector;
		float Life = 0.f;
		float Width = 4.f;
		/** 이 선 아래(로컬 y 가 큼)로는 그리지 않는다 = 기록 칩 윗변 — 칩 글자 위로 꼬리·떨어지는 불꽃이 지나가지 않게. */
		float FloorY = TNumericLimits<float>::Max();
		FLinearColor Color = FLinearColor::White;
	};
	TArray<FScreenSpark> ScreenSparks;
	FRandomStream ScreenSparkRng = FRandomStream(0x2D5A);
	int32 ScreenSparksSpawned = 0;
	int32 ScreenSparksPeak = 0;

	/** 재생 중 낸 소리 — 건너뛰기 때 바로 끈다(짧은 단발음이라 끝나면 저절로 정리). */
	TArray<TWeakObjectPtr<UAudioComponent>> ClimbSounds;

	/** 첫 돌파에서 LoadSynchronous 끊김이 없게 재생 시작 때 미리 붙잡아 둔다(톡·퐁·도장·덜컹). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> PreloadedClimbSounds;
	int32 ClimbSoundsPlayed = 0;
};
