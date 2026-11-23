// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Engine/GameInstance.h"
#include "Manager/EmployeeManager.h"
#include "Table/BuildingSkinData.h"
#include "Data/EntitySaveData.h"
#include "Data/FactorySaveData.h"
#include "Data/ProductionOrderData.h"
#include "Data/GameAudioSettings.h"
#include "Data/GameSettings.h"
#include "Data/RecruitmentData.h"
#include "Data/GachaRecruitmentData.h"
#include "Data/ShopSaveData.h"
#include "Data/QuestSaveData.h"
#include "Data/AttendanceSaveData.h"
#include "Data/MailboxSaveData.h"
#include "Data/LiveOpsSaveData.h"
#include "Data/BuildingTraitSaveData.h"
#include "Data/CityAcqSaveData.h"
#include "Data/ShippedRecord.h"
#include "Data/BuildingSkinGachaSaveData.h"
#include "Data/WorldMapTypes.h"
#include "Manager/MineManager.h"
#include "Manager/WorldFactoryManager.h"
#include "Enum/ResourceType.h"
#include "Enum/RawMaterialType.h"
#include "Enum/ItemType.h"
#include "Enum/CompanyTitle.h"
#include "Enum/CountryType.h"
#include "Data/EmployeeEquipmentData.h"
#include "Data/SideContentSaveData.h"
#include "Data/ManufacturingDevelopmentLedger.h"
#include "Data/FacilityInstantFinishTransaction.h"
#include "Data/RewardClaimTransaction.h"
#include "Data/OperationAccelerationTransaction.h"
#include "Data/OperationRerunTransaction.h"
#include "Data/ShopPurchaseTransaction.h"
#include "Data/CloudUnresolvedOp.h"
#include "Data/RankingReportTransaction.h"
#include "Data/PlayerSessionRules.h"
#include "GameSaveData.generated.h"

USTRUCT(BlueprintType)
struct FGameSaveData
{
    GENERATED_BODY()

    // ===== 계정 귀속 (Firebase 3단계 §6.1) =====

    // 이 진행의 주인 pid. 비어 있으면 표시 없음 ― 첫 세션 응답이 그 pid 로 표시한다. 온라인 슬롯만 쓴다
    UPROPERTY(SaveGame)
    FString OwnerPid;

    // 이 세이브가 이어받은 클라우드 백업 세대(설계 §6.2 세대 검사). 새 게임 = 0
    UPROPERTY(SaveGame)
    int64 CloudBaseGeneration = 0;

    UPROPERTY(SaveGame)
    int32 NextEmployeeID = 1;

    // ===== Inventory System =====

    // 보유 중인 건물 스킨 목록
    UPROPERTY(SaveGame)
    TArray<FBuildingSkinInstance> OwnedBuildingSkins;

    // TODO: 향후 확장
    // UPROPERTY(SaveGame)
    // TArray<FBuildingItemInstance> OwnedBuildingItems;

    // ===== Building System =====

    // 스폰된 건물 데이터
    UPROPERTY(SaveGame, BlueprintReadOnly)
    TArray<FBuildingEntitySaveData> Buildings;

    // 오피스 데이터 (BuildingIndex를 Key로 사용)
    UPROPERTY(SaveGame)
    TMap<int32, FOfficeSaveData> OfficeDataMap;

    // 제조 개발 포인트와 같은 스냅샷에 온라인 지급 범위와 오프라인 정산 끝을 보존한다.
    UPROPERTY(SaveGame)
    TArray<FManufacturingOnlineInterval> ManufacturingOnlineIntervals;

    UPROPERTY(SaveGame)
    FDateTime ManufacturingLastOfflineSettledEndUtc;

    // 보유 재화 (Brick, Money, Diamond 등)
    UPROPERTY(SaveGame)
    TMap<EResourceType, int64> ResourceBank;

    // 도시 기체의 마지막 수령 시각은 맵 왕복과 재실행에도 유지한다.
    UPROPERTY(SaveGame)
    TMap<FName, int64> AmbientAircraftBonusLastClaimUnix;

    // 건물 해금 레벨 (1~40, Building1부터 순차적으로 해금)
    UPROPERTY(SaveGame)
    int32 UnlockedConstructionLevel = 1;

    // Factory 데이터 (FactoryID를 키로 사용)
    UPROPERTY(SaveGame)
    TMap<FName, FFactorySaveData> FactoryData;

    // ===== Office Recruitment System =====

    // 오피스별 채용 데이터 (BuildingIndex를 Key로 사용)
    // 자리 수, 채용 카드, 타이머 등 관리
    UPROPERTY(SaveGame)
    TMap<int32, FOfficeRecruitmentData> OfficeRecruitmentMap;

    // 일반 채용권 지급에 반영된 계정 전체 영구 직원 정원의 최고치. 감소시키지 않는다.
    UPROPERTY(SaveGame)
    int32 CreditedPermanentEmployeeCapacity = 0;

    // ===== GDS Discovery Codex =====

    // 발견한 (산업|장르|소재) 조합 — 출시 확정 시 기록, 도감(Phase 6)의 데이터
    UPROPERTY(SaveGame)
    TArray<FString> DiscoveredCombos;

    // 건물별 출시작 이력. 도감 [출시작] 탭은 산업별로 합산한다.
    UPROPERTY(SaveGame)
    TArray<FShippedProjectRecord> ShippedProjects;

    // ===== Production Order System =====

    // 생산 주문서 목록 (제조업 양산 시스템)
    UPROPERTY(SaveGame)
    TArray<FProductionOrder> ProductionOrders;

    // 다음 주문 ID
    UPROPERTY(SaveGame)
    int32 NextProductionOrderID = 1;

    // ===== Building Index System =====

    // 다음 건물 인덱스 (새 건물 생성 시 사용)
    UPROPERTY(SaveGame)
    int32 NextBuildingIndex = 1;

    // ===== City Plot System =====

    // 소유한 도시 블록(부지) PlotId 목록 (DT_CityPlot RowName)
    UPROPERTY(SaveGame, BlueprintReadOnly)
    TArray<FName> OwnedPlotIds;

    // 도박 인수 상태 (key -> {state,R}) (2026-06-26)
    UPROPERTY(SaveGame)
    TMap<int32, FCityAcqSave> CityAcq;

    // ===== Mission System =====

    // 진행 중 미션 (DT_Mission RowName). NAME_None = 체인 끝/없음.
    // 신규 게임은 세이브 자체가 없으므로 MissionManager가 오프닝 시작 미션으로 초기화
    UPROPERTY(SaveGame)
    FName CurrentMissionID;

    // 현재 미션의 저장 가능한 카운트 진행도. M4에서는 책상 개수가 아니라 배치한 좌석 수다.
    UPROPERTY(SaveGame)
    int32 CurrentMissionProgress = 0;

    // 현재 미션의 조건 달성 후 수동 최종 클레임을 기다리는 상태.
    // CurrentMissionID와 함께 저장하며, 복원 시 체인 마지막 행에만 적용한다.
    UPROPERTY(SaveGame)
    bool bCurrentMissionReadyToClaim = false;

    // 도출형 튜토리얼 미션의 래치 걸음이 속한 미션 ID. 같은 미션으로 복원될 때만 아래 래치를 되살린다.
    UPROPERTY(SaveGame)
    FName DerivedMissionLatchID;

    // 도달형으로 다시 물어볼 수 없는 걸음(SP 투자·별 강화 시도·설명 열람 등)의 래치 이름
    UPROPERTY(SaveGame)
    TArray<FName> DerivedMissionLatches;

    // 마지막 필수 미션(M31) 수령까지 끝난 명시적 튜토리얼 완료 상태. GoalBoard 언락 여부를 대용하지 않는다.
    UPROPERTY(SaveGame)
    bool bTutorialCompleted = false;

    // ===== Goal Board (튜토리얼 체인 종료 후 미션판 — 스펙 2026-08-02 §5.2) =====
    UPROPERTY(SaveGame)
    bool bGoalBoardUnlocked = false;

    // 최초 보상 수령 이력. 후속 목표의 선행 조건으로 사용한다.
    UPROPERTY(SaveGame)
    TArray<FName> CompletedGoalIDs;

    UPROPERTY(SaveGame)
    TMap<FName, int64> GoalEventProgressByID;

    // 반복 목표의 보상 수령 횟수.
    UPROPERTY(SaveGame)
    TMap<FName, int32> GoalSuccessCountsByID;

    UPROPERTY(SaveGame)
    TArray<FName> ReadyGoalIDs;

    UPROPERTY(SaveGame)
    FName ActiveGuideGoalID;

    // ===== Panel Intro (패널 최초 진입 코치마크 — 스펙 2026-08-12) =====

    // 코치마크를 이미 본 패널 (DT_PanelIntro.PanelKey). 미션 진행과 무관하게 패널별 1회
    UPROPERTY(SaveGame)
    TArray<FName> SeenPanelIntros;

    // 제스처 힌트 졸업 카운트 (키 = CatchHintRules::KeyDoze/KeyBolt, 값 = 캐치 성공 횟수)
    UPROPERTY(SaveGame)
    TMap<FName, int32> GestureHintCounts;

    // ===== Item Inventory System =====

    // 소비성 아이템 인벤토리 (채용권, 강화 재료 등)
    UPROPERTY(SaveGame)
    TMap<EItemType, int32> ItemInventory;

    // ===== Gacha Recruitment System =====

    // 가챠 뽑기 데이터 (천장, 마일리지)
    UPROPERTY(SaveGame)
    FGachaRecruitmentData GachaRecruitmentData;

    UPROPERTY(SaveGame)
    FEmployeeEquipmentState EmployeeEquipmentState;

    // ===== Shop System =====

    // 상점 구매 한도/리셋 상태
    UPROPERTY(SaveGame)
    FShopSaveData ShopSaveData;

    // ===== Quest Ledger (일일/주간/업적 — 스펙 2026-09-13 §3) =====
    UPROPERTY(SaveGame)
    FQuestSaveData QuestSaveData;

    // ===== 출석 (28일 순환 — 스펙 2026-09-13 §4) =====
    UPROPERTY(SaveGame)
    FAttendanceSaveData AttendanceSaveData;

    // ===== 우편함 (시스템/글로벌 메일 — 스펙 2026-09-13 §5) =====
    UPROPERTY(SaveGame)
    FMailboxSaveData MailboxSaveData;

    // ===== 라이브옵스 (이벤트 진행 · 읽은 공지 — 스펙 2026-09-13 §6) =====
    UPROPERTY(SaveGame)
    FLiveOpsSaveData LiveOpsSaveData;

    // 접속·하루 첫 한가한 순간 자동 창(출석 → 새 공지)을 그날 이미 띄웠는가
    UPROPERTY(SaveGame)
    FEntryPopupSaveData EntryPopupSaveData;

    // ===== Building Trait System (BUILDING_TRAIT_SYSTEM v1.1) =====

    // 글로벌 특성 인벤토리 (보유 특성 + 도감 + dust + 가챠 천장/마일리지)
    UPROPERTY(SaveGame)
    FBuildingTraitInventory BuildingTraitInventory;

    // 스킨 가챠 천장/마일리지 (소유 스킨은 위 OwnedBuildingSkins 가 저장소)
    UPROPERTY(SaveGame)
    FBuildingSkinGachaInventory BuildingSkinGachaInventory;

    // ===== Audio Settings =====

    // 오디오 설정 (볼륨, 음소거 등)
    UPROPERTY(SaveGame)
    FGameAudioSettings AudioSettings;

    // 게임 설정 (그래픽 품질/FPS/연출 감소)
    UPROPERTY(SaveGame)
    FGameSettings GameSettings;

    // ===== 본사 레벨 시스템 =====
    UPROPERTY(SaveGame)
    int32 HQLevel = 1;

    // ===== 회사 등급 시스템 =====
    UPROPERTY(SaveGame)
    ECompanyTitle CompanyTitle = ECompanyTitle::Small;

    // ===== 누적 통계 (등급 조건 평가용) =====
    UPROPERTY(SaveGame)
    int32 TotalProjectsCompleted = 0;

    UPROPERTY(SaveGame)
    int32 AGradeProjectsCompleted = 0;

    UPROPERTY(SaveGame)
    int32 SGradeProjectsCompleted = 0;

    // ===== 랭킹 시스템 =====

    // 누적 총 매출 (랭킹 정렬 기준)
    UPROPERTY(SaveGame)
    int64 TotalRevenueEarned = 0;

    // 프로필 이미지 ID (DT_ProfileImage의 ImageID, 기본 0 = 빌딩1)
    UPROPERTY(SaveGame)
    int32 ProfileImageID = 0;

    // ===== 월드맵 생산 시스템 =====

    // 완성품 창고 (WorldMapManager 소유, Key = FIntPoint(CompanyType, ProjectIndex))
    UPROPERTY(SaveGame)
    TMap<FIntPoint, int64> WorldMap_ProductInventory;

    // 완성품 등급 (uint8로 저장, EQualityGrade로 캐스트)
    UPROPERTY(SaveGame)
    TMap<FIntPoint, uint8> WorldMap_ProductGrades;

    // 저장 시점의 경제 시각(UGameClockSubsystem::GetEconomyNowUtc). 채광·공장 라인 시각과 주문 만료 시각이 이 축 위에 있다.
    // 다음 실행의 첫 로드가 이 값에서 경제 시계를 이어 가고, 서버 시각과의 공백은 오프라인 상한까지만 흐른 것으로 친다.
    UPROPERTY(SaveGame)
    FDateTime EconomyClockUtc;

    // 나라 × 산업 시장 수요 게이지 상태 (CountryMarketManager 소유)
    UPROPERTY(SaveGame)
    TArray<FCountryMarketState> WorldMap_CountryMarketStates;

    // ===== 채광 시스템 (UMineManager) =====
    // 오프라인 catchup 은 세션 서브시스템 OnOfflineGainsRequested(서버 경과 초)가 권위 (12h 캡, 1.0x 효율 + Storage 자연 캡).
    UPROPERTY(SaveGame)
    TMap<ECountryType, FCountryMineData> WorldMap_MineData;

    // ===== 월드 공장 시스템 (UWorldFactoryManager) =====
    // 국가별 라인 진행/완성 상태 + 강화 레벨. LineElapsedSec 누적 모델 → 자체 LastTick 불필요.
    // 오프라인 catchup 은 세션 서브시스템 OnOfflineGainsRequested(서버 경과 초)가 권위 (12h 캡, 0.2x 효율).
    UPROPERTY(SaveGame)
    TMap<ECountryType, FCountryFactoryData> WorldMap_FactoryData;

    UPROPERTY(SaveGame)
    TArray<FFacilityInstantFinishTransaction> PendingFacilityInstantFinishes;

    // 서버 경제 모드의 보상 수령·운영 가속 저널 ― 서버가 확정할 때까지 같은 opId 로 재전송한다
    UPROPERTY(SaveGame)
    TArray<FRewardClaimTransaction> PendingRewardClaims;

    UPROPERTY(SaveGame)
    TArray<FOperationAccelerationTransaction> PendingOperationAccelerations;

    // 서버 재출시권 소모가 확정될 때까지 같은 opId 로 재전송한다.
    UPROPERTY(SaveGame)
    TArray<FOperationRerunTransaction> PendingOperationReruns;

    // 자동 재출시 전체 스위치 ― 건물별 스위치(FOfficeSaveData::bRerunAuto)와 함께 켜져 있어야 쓴다
    UPROPERTY(SaveGame)
    bool bRerunAutoEnabled = false;

    // 자리를 비운 동안 자동 재출시로 돌렸지만 아직 차감하지 못한 재출시권 수
    UPROPERTY(SaveGame)
    int32 PendingOfflineRerunTickets = 0;

    // 서버 경제 상점 구매 저널 ― Money 행은 응답 spent 로 기기 Money 를 opId 당 정확히 1회 뺀다(저널 제거와 같은 스냅샷)
    UPROPERTY(SaveGame)
    TArray<FShopPurchaseTransaction> PendingShopPurchases;

    // 처리 여부를 아직 모르는 직접 지출·아이템 소모의 opId 기억 ― 같은 행동을 다시 요청하면 이 opId 로 보내 이중 차감을 막는다.
    // 보내기 전에 남기고 확정 응답이 지운다(디스크 사본 = 별도 슬롯 UCloudUnresolvedOpsSave, 로드 때 합친다). 같은 행동이라도 수량이 다르면 따로 남고,
    // 오래되면 서버에 그 결제 상태를 묻는다(차감됐으면 문의 코드 안내 ― 되돌려 주기는 운영자). 서버 영수증 보존 기간이 지나면 버린다. 소유 = UCloudEconomySubsystem
    UPROPERTY(SaveGame)
    TArray<FCloudUnresolvedOp> UnresolvedEconomyOps;

    // 랭킹 보고 저널(동시에 1건) ― 미확정이면 같은 opId·같은 바디로 다시 보낸다
    UPROPERTY(SaveGame)
    FRankingReportTransaction PendingRankingReport;

    // 주간매출 중 아직 보고 저널에 싣지 않은 사업 매출 누산분. 저널을 만들면 전액이 저널로 옮겨 가고(여기는 0),
    // 보류·거절된 저널의 몫은 여기로 돌아온다 ― 미보고 합계 = 이 값 + 대기 저널의 WeeklyDelta. 소유 = URankingManagerSubsystem
    UPROPERTY(SaveGame)
    int64 UnreportedWeeklyRevenue = 0;

    // 세션 열기 저널(동시에 1건) ― 응답 적용 전에 앱이 죽어도 다음 실행이 같은 opId 로 리플레이를 받는다. 소유 = UPlayerSessionSubsystem
    UPROPERTY(SaveGame)
    FPlayerSessionOpenJournal PendingSessionOpen;

    // 서버 기준점 이후 이 기기에서 실제로 게임이 돈 초 ― 다음 열기가 오프라인 구간에서 뺀다(크래시 뒤에도). 소유 = UPlayerSessionSubsystem
    UPROPERTY(SaveGame)
    double UnsyncedOnlineSeconds = 0.0;

    // ===== 무역 주문서 시스템 =====

    UPROPERTY(SaveGame)
    TArray<FTradeOrder> TradeOrders_Active;

    UPROPERTY(SaveGame)
    int32 TradeOrders_NextOrderId = 1;

    UPROPERTY(SaveGame)
    int32 TradeOrders_ComboCount = 0;

    // ===== 사이드 컨텐츠 (연수원·스카이라인·출장) =====
    UPROPERTY(SaveGame)
    FSideContentSaveData SideContentSaveData;

    UPROPERTY(SaveGame)
    TArray<FString> OfflineEconomyClaimKeys;

    UPROPERTY(SaveGame)
    FString OfflineTradeDiamondDayKey;

    UPROPERTY(SaveGame)
    int32 OfflineTradeDiamondCreditedToday = 0;

    UPROPERTY(SaveGame)
    FDateTime OfflineLastSaveUtc;
};

UCLASS()
class COMPANYGROWTHRENEWAL_API USaveGame_GameData : public USaveGame
{
    GENERATED_BODY()

public:
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Save")
    FGameSaveData GameData;

    UPROPERTY(VisibleAnywhere, Category = "Save")
    FString SaveSlotName = TEXT("GameSlot");

    UPROPERTY(VisibleAnywhere, Category = "Save")
    uint32 UserIndex = 0;
};
