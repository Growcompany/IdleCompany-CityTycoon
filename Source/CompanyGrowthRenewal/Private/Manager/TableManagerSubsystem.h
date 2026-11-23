// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Engine/DataTable.h"
#include "Engine/StreamableManager.h"
#include "Table/BuildableCardTable.h"
#include "Enum/InteractableType.h"
#include "Enum/WidgetType.h"
#include "Enum/ResourceType.h"
#include "Table/InteractableInfo.h"
#include "Table/BuildingData.h"
#include "Table/WorkerCosmeticTable.h"
#include "Table/FunnyWorkerCosmeticTable.h"
#include "Table/FunnyPartPoolTable.h"
#include "Table/FunnyWardrobeTable.h"
#include "Table/FunnyGarmentStyleTable.h"
#include "Table/FunnyExpressionTable.h"
#include "Table/FFunnyFaceStyleTable.h"
#include "Table/ResourceInfo.h"
#include "Table/BuildingSkinData.h"
#include "Table/BuildingLightData.h"
#include "Entity/Officeworker/Officeworker.h"
#include "Table/DecorationCardTable.h"
#include "Table/DecorationCatalogTable.h"
#include "Table/DecorationData.h"
#include "Table/WorkstationCardTable.h"
#include "Table/WorkstationTable.h"
#include "Table/TierRankTitleTable.h"
#include "Table/UIIconData.h"
#include "Table/ProjectDataTable.h"
#include "Table/ProjectGenreTable.h"
#include "Table/IndustryProfileTable.h"
#include "Table/CriticDisplayTable.h"
#include "Table/ReviewCommentTable.h"
#include "Enum/ProductionDiscipline.h"
#include "Table/VFXTable.h"
#include "Table/TierUnlockData.h"
#include "Table/CountryInfoTable.h"
#include "Table/CountryDemandTable.h"
#include "Table/CountryMarketRoleTable.h"
#include "Table/CompanyInfoTable.h"
#include "Table/HQLevelData.h"
#include "Table/MissionTable.h"
#include "Table/GoalTable.h"
#include "Table/QuestTable.h"
#include "Table/AttendanceTable.h"
#include "Table/BusinessTripCardTable.h"
#include "Table/CompanyFeatureUnlockTable.h"
#include "Table/SideDungeonLootTable.h"
#include "Table/SkylineFloorTable.h"
#include "Table/SkylineTowerTable.h"
#include "Table/SkylineTenantTable.h"
#include "Table/TrainingCourseTable.h"
#include "Table/TrainingTopicTable.h"
#include "Table/LiveOpsTables.h"
#include "Table/PanelIntroTable.h"
#include "Table/HelpTable.h"
#include "Table/CloudErrorTextTable.h"
#include "Table/LoadingTipTable.h"
#include "Table/MenuUnlockData.h"
#include "Table/ProfileImageData.h"
#include "Table/ProductRecipeTable.h"
#include "Table/DepartmentDisplayTable.h"
#include "Table/QualityGradeDisplayTable.h"
#include "Table/EmployeePotentialDisplayTable.h"
#include "Table/TradeOrderTierDisplayTable.h"
#include "Table/StepDisplayNameTable.h"
#include "Table/DisciplineDisplayTable.h"
#include "Table/UIVFXTexTable.h"
#include "Table/PanelThemeTable.h"
#include "Table/LaunchLootBandTable.h"
#include "Table/ShopItemTable.h"
#include "Table/LaunchLootTable.h"
#include "Table/TradeOrderBalanceTable.h"
#include "Table/MarketBalanceTable.h"
#include "Table/InstantFinishBalanceTable.h"
#include "Table/AccelerationTicketTable.h"
#include "Data/BuildingEnhancementData.h"
#include "Data/WorldFactoryUpgradeData.h"
#include "Data/MineUpgradeData.h"
#include "Data/FactoryUpgradeData.h"
#include "Table/FactoryAppearanceTable.h"
#include "Table/BuildingTraitTable.h"
#include "Table/BuildingTraitSetBonusTable.h"
#include "Enum/BuildingTraitCategory.h"
#include "Table/OfficeStarterPresetTable.h"
#include "Table/EventChoiceIconTable.h"
#include "Table/CityPlotData.h"
#include "Table/CityMapPlotRow.h"
#include "Data/CityMapConfig.h"
#include "Table/CityDressingData.h"
#include "Table/CityCompanyData.h"
#include "Table/EmployeeEquipmentTable.h"
#include "Table/GachaBoxVisualTable.h"
#include "Table/GachaIconBoundsTable.h"
#include "Table/GachaOddsTable.h"
#include "TableManagerSubsystem.generated.h"

UCLASS()
class COMPANYGROWTHRENEWAL_API UTableManagerSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    UTableManagerSubsystem();

    const TMap<FName, FDecorationCatalogRow>& GetDecorationCatalog() const { return DecorationCatalog; }

    const TMap<FName, FEmployeeEquipmentDefinitionRow>& GetEmployeeEquipmentDefinitions() const { return EmployeeEquipmentDefinitions; }
    const FEmployeeEquipmentDefinitionRow* FindEmployeeEquipmentDefinition(FName Id) const { return EmployeeEquipmentDefinitions.Find(Id); }
    const TMap<FName, FEmployeeEquipmentEffectRow>& GetEmployeeEquipmentEffects() const { return EmployeeEquipmentEffects; }
    const FEmployeeEquipmentEffectRow* FindEmployeeEquipmentEffect(FName Id) const { return EmployeeEquipmentEffects.Find(Id); }
    const TMap<FName, FEmployeeEquipmentAppearanceRow>& GetEmployeeEquipmentAppearances() const { return EmployeeEquipmentAppearances; }
    const FEmployeeEquipmentAppearanceRow* FindEmployeeEquipmentAppearance(FName Id) const { return EmployeeEquipmentAppearances.Find(Id); }
    const TMap<FName, FEmployeeEquipmentGradeRow>& GetEmployeeEquipmentGrades() const { return EmployeeEquipmentGrades; }
    const TMap<FName, FEmployeeEquipmentSlotRow>& GetEmployeeEquipmentSlots() const { return EmployeeEquipmentSlots; }
    const TMap<FName, FEmployeeEquipmentBannerRow>& GetEmployeeEquipmentBanners() const { return EmployeeEquipmentBanners; }
    const FEmployeeEquipmentBannerRow* FindEmployeeEquipmentBanner(FName Id) const { return EmployeeEquipmentBanners.Find(Id); }
    const TMap<FName, FEmployeeEquipmentEconomyRow>& GetEmployeeEquipmentEconomies() const { return EmployeeEquipmentEconomies; }
    const FEmployeeEquipmentEconomyRow* FindEmployeeEquipmentEconomy(FName Id) const { return EmployeeEquipmentEconomies.Find(Id); }
    const FEmployeeEquipmentEconomyRow* GetEmployeeEquipmentEconomy() const { return FindEmployeeEquipmentEconomy(TEXT("Default")); }
    const FEmployeeEquipmentGradeRow* FindEmployeeEquipmentGrade(EEmployeeEquipmentGrade Grade) const
    { for (const auto& Pair : EmployeeEquipmentGrades) if (Pair.Value.Grade == Grade) return &Pair.Value; return nullptr; }
    const FEmployeeEquipmentSlotRow* FindEmployeeEquipmentSlot(EEmployeeEquipmentSlot EquipmentSlot) const
    { for (const auto& Pair : EmployeeEquipmentSlots) if (Pair.Value.EquipmentSlot == EquipmentSlot) return &Pair.Value; return nullptr; }

    // 행이 없으면 nullptr + Warning ― DT 행·쿠킹 누락이 빈 상자 그림과 로그로 바로 드러나게
    const FGachaBoxVisualRow* GetGachaBoxVisual(EGachaBoxType BoxType) const;
    const FGachaIconBoundsRow* GetGachaIconBounds(const FSoftObjectPath& TexturePath) const;

    // 뽑기 확률·천장 표 (행 이름 = GachaOddsRows). 행이 없으면 nullptr + Warning ― 코드 폴백 값 없음
    const FGachaRarityOddsRow* FindGachaRarityOdds(FName RowId) const;
    const FGachaPityRuleRow* FindGachaPityRule(FName RowId) const;
    // Recruit_Normal_HR* 행을 HRAnchor 오름차순으로. 포인터는 다음 InitializeGachaOddsTables 전까지 유효
    TArray<const FGachaRarityOddsRow*> GetRecruitNormalAnchors() const;

    /** Subsystem 초기화 */
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    /** WidgetClass 반환 */
    UFUNCTION(BlueprintCallable, Category = "UI")
    TSubclassOf<UUserWidget> GetWidgetClass(EWidgetType Type) const;

    // Buildable
    UFUNCTION(BlueprintCallable, Category = "Build")
    TArray<FBuildableCardTable> GetBuildableInfos() const;

    UFUNCTION(BlueprintCallable, Category = "Build")
    bool GetBuildableInfo(FName RowName, FBuildableCardTable& OutInfo) const;

    // Interactable

    // 주어진 RowName에 해당하는 FInteractableInfo (메인 테이블) 데이터를 가져옵니다.
    UFUNCTION(BlueprintCallable, Category = "Interactable")
    FInteractableInfo GetInteractableInfo(FName RowName, bool& bOutSuccess) const;

    // 주어진 RowName에 해당하는 FBuildingData를 가져옵니다.
    UFUNCTION(BlueprintCallable, Category = "Table Manager")
    FBuildingData GetBuildingData(FName RowName, bool& bOutSuccess) const;

    // 테스트용 ProductionOrder 일괄 spawn 시드
    UFUNCTION(BlueprintCallable, Category = "Test")
    UDataTable* GetTestProductionOrdersTable() const { return TestProductionOrdersTable; }

    // 테스트용 자원 시나리오 시드 (Default/Rich/Poor/Empty)
    UFUNCTION(BlueprintCallable, Category = "Test")
    UDataTable* GetTestResourceScenariosTable() const { return TestResourceScenariosTable; }

    // 개발용 진행 상태 프리셋 (Early/Mid/Late)
    UFUNCTION(BlueprintCallable, Category = "Test")
    UDataTable* GetDevProgressPresetTable() const { return DevProgressPresetTable; }

    // 프리셋별 빌딩 스펙 행 (PresetID 로 묶임)
    UFUNCTION(BlueprintCallable, Category = "Test")
    UDataTable* GetDevPresetBuildingTable() const { return DevPresetBuildingTable; }

    // EmployeeManager에서 접근할 수 있도록 Getter 함수들
    UFUNCTION(BlueprintCallable, Category = "Employee Names")
    UDataTable* GetLastNameDataTable() const { return LastNameDataTable; }

    UFUNCTION(BlueprintCallable, Category = "Employee Names")
    UDataTable* GetFirstNameDataTable() const { return FirstNameDataTable; }

    // Worker Cosmetic (AFunnyOfficeworker 외형: 색 + 안경). RowName = "D{dept}_R{rank}_T{tier}".
    UFUNCTION(BlueprintCallable, Category = "Worker Cosmetic")
    FWorkerCosmeticTable GetWorkerCosmeticData(FName RowName, bool& bOutSuccess) const;

    // Funny Worker (파츠 메시 픽 + 슬롯 틴트). DT 미생성 상태에서도 안전하게 빈 결과로 degrade 한다.
    FFunnyWorkerCosmeticTable GetFunnyWorkerCosmeticData(FName RowName, bool& bOutSuccess) const;
    TArray<FFunnyPartPoolTable> GetFunnyPartPool(EFunnyPartSlot PartSlot, EEmployeeGender Gender) const;
    const FFunnyPartPoolTable* FindFunnyPartRow(FName RowId) const { return FunnyPartRowsById.Find(RowId); }
    // 평상복 색 — 부서가 아니라 EmployeeID 로 뽑는다. 풀이 비면 폴백색을 돌려준다.
    FLinearColor PickWardrobeColor(EFunnyWardrobeCategory Category, int32 EmployeeID) const;
    // 의상 존 파라미터 — 행이 없으면 nullptr 이고 호출부는 단색으로 떨어진다.
    const FFunnyGarmentStyleTable* FindGarmentStyle(FName MeshName) const { return FunnyGarmentStyles.Find(MeshName); }
    // 표정 → 얼굴 판 칸. 행이 없으면 nullptr (표정마다 Warning 1회 — DT 재임포트 누락이 바로 보이게).
    const FFunnyExpressionTable* GetFunnyExpressionFace(EWorkerFaceExpression Expression) const;
    const TArray<FFunnyFaceStyleTable>& GetFunnyFaceStyles() const { return FunnyFaceStyles; }
    // 런타임 캐시와 에디터 프리뷰가 동일한 행 검증 및 정렬을 사용한다.
    static bool BuildFunnyFaceStyles(const UDataTable* DataTable, TArray<FFunnyFaceStyleTable>& OutStyles);

    // Resource Data
    UFUNCTION(BlueprintCallable, Category = "Resource")
    FResourceInfo GetResourceInfo(EResourceType ResourceType, bool& bOutSuccess) const;

    // BuildingSkin Data
    UFUNCTION(BlueprintCallable, Category = "BuildingSkin")
    FBuildingSkinData GetBuildingSkinData(int32 SkinID, bool& bOutSuccess) const;

    // 희귀도별 BuildingSkin 목록 조회
    UFUNCTION(BlueprintCallable, Category = "BuildingSkin")
    TArray<FBuildingSkinData> GetBuildingSkinsByRarity(ELootBoxRarity Rarity) const;

    // BuildingLight Data
    UFUNCTION(BlueprintCallable, Category = "BuildingLight")
    FBuildingLightData GetBuildingLightData(int32 LightID, bool& bOutSuccess) const;

    UFUNCTION(BlueprintCallable, Category = "BuildingLight")
    TArray<FBuildingLightData> GetBuildingLightsByRarity(ELootBoxRarity Rarity) const;

    // 모든 BuildingLight 행 (희귀도 무관, 카드 일괄 표시용)
    UFUNCTION(BlueprintCallable, Category = "BuildingLight")
    TArray<FBuildingLightData> GetAllBuildingLights() const;

    // 모든 테이블이 완전히 초기화되었는지 확인
    UFUNCTION(BlueprintCallable, Category = "Table Manager")
    bool IsFullyInitialized() const;

    // Decoration Data
    UFUNCTION(BlueprintCallable, Category = "Decoration")
    TArray<FDecorationCardTable> GetDecorationCardInfos() const;

    UFUNCTION(BlueprintCallable, Category = "Decoration")
    TArray<FDecorationCardTable> GetDecorationCardsByCategory(EDecorationCategory Category) const;

    UFUNCTION(BlueprintCallable, Category = "Decoration")
    TArray<FDecorationCardTable> GetDecorationCardsBySurface(EDecorationSurface Surface) const;

    UFUNCTION(BlueprintCallable, Category = "Decoration")
    FDecorationCardTable GetDecorationCardInfo(FName RowName, bool& bOutSuccess) const;

    UFUNCTION(BlueprintCallable, Category = "Decoration")
    FDecorationData GetDecorationData(FName RowName, bool& bOutSuccess) const;

    // OfficeStarterPreset
    UFUNCTION(BlueprintCallable, Category = "Office")
    FOfficeStarterPresetRow GetStarterPresetRow(FName RowName, bool& bOutSuccess) const;

    // FootprintCells 버킷 + BuildingIndex로 변형 결정 (BuildingIndex % 해당 버킷 변형 수). 행 없으면 bOutSuccess=false
    UFUNCTION(BlueprintCallable, Category = "Office")
    FOfficeStarterPresetRow GetStarterPresetForBuilding(int32 FootprintCells, int32 BuildingIndex, bool& bOutSuccess) const;

    UFUNCTION(BlueprintCallable, Category = "Office")
    FIndustryMoodPaletteRow GetIndustryMoodPalette(ECompanyType Industry, bool& bOutSuccess) const;

    // Workstation Data
    UFUNCTION(BlueprintCallable, Category = "Workstation")
    TArray<FWorkstationCardTable> GetWorkstationCardInfos() const;

    UFUNCTION(BlueprintCallable, Category = "Workstation")
    FWorkstationCardTable GetWorkstationCardInfo(FName RowName, bool& bOutSuccess) const;

    UFUNCTION(BlueprintCallable, Category = "Workstation")
    TArray<FWorkstationCardTable> GetWorkstationCardsByType(EWorkstationType InWorkstationType) const;

    /** 책상 선형 업그레이드 행. 누락 시 nullptr이며 코드 폴백을 만들지 않는다. */
    const FComputerSetupLevelData* FindWorkstationSetupLevelData(EComputerSetupLevel Level) const;

    const FWorkstationUpgradeDefinition* FindWorkstationUpgradeDefinition(EWorkstationUpgradeType Type) const;

    // UI Icon Data
    UFUNCTION(BlueprintCallable, Category = "UI Icon")
    FUIIconData GetUIIconData(FName RowName, bool& bOutSuccess) const;

    UFUNCTION(BlueprintCallable, Category = "UI Icon")
    TArray<FUIIconData> GetUIIconsByCategory(EUIIconCategory Category) const;

    // General VFX Data
    UFUNCTION(BlueprintCallable, Category = "VFX")
    FVFXTableRow GetVFXData(EVFXType VFXType, bool& bOutSuccess) const;

    // VFX 에셋 직접 반환 (로드 포함)
    UFUNCTION(BlueprintCallable, Category = "VFX")
    UNiagaraSystem* GetVFXAsset(EVFXType VFXType);

    // Tier Unlock Data
    UFUNCTION(BlueprintCallable, Category = "Tier Unlock")
    FTierUnlockData GetTierUnlockData(int32 Tier, bool& bOutSuccess) const;

    // 1..Tier 까지 누적 해금된 강화 타입 전체
    UFUNCTION(BlueprintCallable, Category = "Tier Unlock")
    TArray<EBuildingEnhancementType> GetUnlockedEnhancementsUpToTier(int32 Tier) const;

    // HQ Level Data
    UFUNCTION(BlueprintCallable, Category = "HQ Level")
    FHQLevelData GetHQLevelData(int32 Level, bool& bOutSuccess) const;

    UFUNCTION(BlueprintPure, Category = "HQ Level")
    int32 GetMaxHQLevel() const { return HQLevelTable.Num(); }

    // Menu Unlock Data
    UFUNCTION(BlueprintCallable, Category = "Menu")
    FMenuUnlockData GetMenuUnlockData(FName ButtonName, bool& bOutSuccess) const;

    // 아이템 해금 ― DT_MenuUnlock 에 아이템 enum 이름과 같은 행이 있으면 그 본사 레벨부터 쓰고 살 수 있다.
    // 행이 없으면 일반 상품은 열림, 해금 행을 전제하는 아이템(ItemUnlockRules::RequiresUnlockRow)은 잠김 + Warning.
    // 보상으로 받는 것은 막지 않는다.
    bool IsItemUnlocked(EItemType ItemType) const;
    // 상점 행 해금 = 대표 아이템과 지급하는 모든 아이템(묶음 구성품)이 해금됐다. 진열 필터와 구매 재확인이 같이 쓴다 ―
    // 서버도 지급 아이템마다 해금을 본다(routes/shop.ts, 잠기면 409 NOT_CLAIMABLE)
    bool IsShopRowUnlocked(const FShopItemTable& Row) const;
    // 아이템 해금 행(없으면 bOutFound=false). 잠금 안내의 레벨 문구용
    FMenuUnlockData GetItemUnlockData(EItemType ItemType, bool& bOutFound) const;

    // Profile Image Data
    UFUNCTION(BlueprintCallable, Category = "Profile")
    FProfileImageData GetProfileImageData(int32 ImageID, bool& bOutSuccess) const;

    UFUNCTION(BlueprintCallable, Category = "Profile")
    TArray<FProfileImageData> GetAllProfileImages() const;

    // Country Info Data
    UFUNCTION(BlueprintCallable, Category = "Country")
    FCountryInfoTable GetCountryInfo(ECountryType CountryType, bool& bOutSuccess) const;

    // 모든 등록된 국가 정보를 배열로 반환 (라우터 패널 등 순회용)
    UFUNCTION(BlueprintCallable, Category = "Country")
    TArray<FCountryInfoTable> GetAllCountryInfos() const;

    // Mission Data (DT_Mission — 미션 체인, RowName = MissionID)
    UFUNCTION(BlueprintCallable, Category = "Mission")
    FMissionTable GetMissionData(FName MissionID, bool& bOutSuccess) const;

    // 미션판 미션 조회 (DT_Goal). 없으면 false
    bool GetGoalData(const FName& RowName, FGoalTable& OutData) const;
    const TMap<FName, FGoalTable>& GetAllGoalData() const { return GoalDataMap; }
    const TArray<FName>& GetGoalRowOrder() const { return GoalRowOrder; }

    // 퀘스트 원장 (DT_Quest — 일일·주간·업적). 없으면 false
    bool GetQuestData(const FName& RowName, FQuestTable& OutData) const;
    const TMap<FName, FQuestTable>& GetAllQuestData() const { return QuestDataMap; }
    const TArray<FName>& GetQuestRowOrder() const { return QuestRowOrder; }

    // 출장 카드 (DT_BusinessTripCard). 없으면 false
    bool GetBusinessTripCard(const FName& CardKey, FBusinessTripCardTable& OutData) const;

    /** 회사 기능 해금 행. 누락·잘못된 레벨은 false로 돌려준다. */
    bool GetCompanyFeatureUnlock(FName FeatureKey, FCompanyFeatureUnlockTable& OutData) const;
    const TArray<FName>& GetBusinessTripCardOrder() const { return BusinessTripCardOrder; }

    // 사이드 컨텐츠 드랍표 (DT_SideDungeonLoot, TableKey 별). 없으면 빈 배열
    const TArray<FSideDungeonLootRow>& GetSideDungeonLootRows(const FName& TableKey) const;

    // 기술 연구소 과정 밴드 (DT_TrainingCourse). 그 과정을 품는 밴드가 없으면 nullptr
    const FTrainingCourseRow* FindTrainingCourseBand(int32 Course) const;
    // 마지막 밴드의 MaxCourse — 최종 과정 수를 코드에 박지 않는다
    int32 GetTrainingMaxCourse() const;

    /** 누적 Course의 업종별 기술과 레벨. 조회 실패 시 nullptr, OutLevel=0. */
    const FTrainingTopicRow* FindTrainingTopic(ECompanyType Company, int32 Course, int32& OutLevel) const;

    // 스카이라인 층 밴드 (DT_SkylineFloor). 그 층을 품는 밴드가 없으면 nullptr
    const FSkylineFloorRow* FindSkylineFloorBand(int32 Floor) const;

    int32 GetSkylineMaxFloor() const;

    // 스카이라인 탑 (DT_SkylineTower). 키는 SortOrder 오름차순
    TArray<FName> GetSkylineTowerKeys() const { return SkylineTowerOrder; }
    const FSkylineTowerRow* GetSkylineTower(FName TowerKey) const { return SkylineTowers.Find(TowerKey); }

    // 스카이라인 입주사 (DT_SkylineTenant), DT 행 순서. 산업 = None 행 + 그 산업 행 / None(콜라보 타워) = 전체 행
    TArray<FName> GetSkylineTenantKeys(ECompanyType Industry) const;
    const FSkylineTenantRow* GetSkylineTenant(FName TenantKey) const { return SkylineTenants.Find(TenantKey); }

    // 출석 보상표 (DT_Attendance — Day 1~28). 없으면 false
    bool GetAttendanceRow(int32 Day, FAttendanceTable& OutData) const;
    int32 GetAttendanceRowCount() const { return AttendanceRows.Num(); }

    // 라이브옵스 콘텐츠 기본값 (DT_LiveOpsEvent / Notice / Mail — DT 행 순서). 서버 운영 콘텐츠(config/liveops)가 오면 키 단위로 그쪽이 덮는다
    const TArray<FLiveOpsEventDef>& GetLiveOpsEvents() const { return LiveOpsEvents; }
    const TArray<FLiveOpsNoticeDef>& GetLiveOpsNotices() const { return LiveOpsNotices; }
    const TArray<FLiveOpsMailDef>& GetLiveOpsMails() const { return LiveOpsMails; }

    // 패널 최초 진입 코치마크 스텝 (DT_PanelIntro, StepIndex 오름차순). 미정의 패널이면 nullptr
    const TArray<FPanelIntroTable>* GetPanelIntroSteps(const FName& PanelKey) const { return PanelIntroMap.Find(PanelKey); }

    // 도움말 "?" 팝오버 한 줄 (DT_Help). 미정의 키면 nullptr ― 호출자가 버튼을 숨긴다
    const FHelpTable* GetHelpRow(const FName& HelpKey) const { return HelpMap.Find(HelpKey); }

    // 서버 에러코드 → 화면 안내 문구 (DT_CloudErrorText). 미등록 코드는 공통 폴백 ― 절대 빈 FText 가 아니다
    FText GetCloudErrorText(FName Code) const { return FCloudErrorTextRules::Resolve(CloudErrorTextMap, Code); }

    // 로딩/전환 하단 팁 행 전체 (DT_LoadingTip). 추첨은 FLoadingTipRules::Pick 이 한다
    const TArray<FLoadingTipTable>& GetLoadingTips() const { return LoadingTipRows; }

    // (Country, Industry) 조합으로 수요 정의 조회
    UFUNCTION(BlueprintCallable, Category = "Country|Demand")
    FCountryDemandTable GetCountryDemand(ECountryType CountryType, ECompanyType Industry, bool& bOutSuccess) const;

    // 모든 등록된 (Country, Industry) 수요 정의 반환 (CountryMarketManager 초기화용)
    UFUNCTION(BlueprintCallable, Category = "Country|Demand")
    TArray<FCountryDemandTable> GetAllCountryDemands() const;

    // 판매 모달용 (Country, Industry) 한 줄 라벨 조회 (예: "거대 소비처", "프리미엄 본거지")
    UFUNCTION(BlueprintCallable, Category = "Country|MarketRole")
    FText GetMarketRole(ECountryType CountryType, ECompanyType Industry, bool& bOutSuccess) const;

    // Company Info Data — 산업 메타 (DisplayName, Icon, AccentColor)
    UFUNCTION(BlueprintCallable, Category = "Company")
    FCompanyInfoTable GetCompanyInfo(ECompanyType CompanyType, bool& bOutSuccess) const;

    // Product Recipe Data (제조업 레시피)
    UFUNCTION(BlueprintCallable, Category = "Recipe")
    FProductRecipeTable GetProductRecipe(ECompanyType CompanyType, int32 ProjectIndex, bool& bOutSuccess) const;

    // Game Project Data (legacy: Game 산업 전용)
    UFUNCTION(BlueprintCallable, Category = "Project")
    FProjectData GetGameProjectData(int32 ProjectIndex, bool& bOutSuccess) const;

    // 스테이지 번호로 프로젝트 데이터 가져오기 (내부적으로 ProjectIndex 계산)
    UFUNCTION(BlueprintCallable, Category = "Project")
    FProjectData GetGameProjectDataByStage(int32 StageNumber, bool& bOutSuccess) const;

    // 산업 + 프로젝트 인덱스로 프로젝트 데이터 조회 (6개 산업 전부 지원)
    // TradeOrder/WorldMap 등 산업 구분이 필요한 호출부에서 사용.
    UFUNCTION(BlueprintCallable, Category = "Project")
    FProjectData GetProjectData(ECompanyType CompanyType, int32 ProjectIndex, bool& bOutSuccess) const;

    // 현재 진입한 빌딩 컨텍스트(CGGameInstance::GetCurrentBuildingCompanyType)로 CompanyType을 자동 resolve
    // 해 프로젝트 데이터를 조회. OfficeMap 내 UI 위젯에서 사용. 현재 CompanyType이 None이면 실패.
    UFUNCTION(BlueprintCallable, Category = "Project")
    FProjectData ResolveProjectData(int32 ProjectIndex, bool& bOutSuccess) const;

    // 회사 타입별 프로젝트 목록 가져오기
    UFUNCTION(BlueprintCallable, Category = "Project")
    TArray<FProjectData> GetProjectsByCompanyType(ECompanyType CompanyType) const;

    // 위와 같은 목록(ProjectIndex 오름차순)을 복사 없이 참조로 돌려준다. 매 프레임 판정처럼 자주 도는 C++ 경로용.
    const TArray<FProjectData>& GetProjectsByCompanyTypeRef(ECompanyType CompanyType) const;

    // ===== GDS Core Loop 데이터층 (착수 발견형) =====

    // 해당 산업에서 UnlockTier <= Tier 인 장르 목록 (착수 화면 발견형 노출용).
    UFUNCTION(BlueprintCallable, Category = "Project")
    TArray<FName> GetUnlockedGenres(ECompanyType Industry, int32 Tier) const;

    // (산업, 장르) 장르 정의(복잡도/해금 티어) 조회. 없으면 false.
    UFUNCTION(BlueprintCallable, Category = "Project")
    bool GetGenreInfo(ECompanyType Industry, FName Genre, FProjectGenreRow& OutRow) const;

    // 산업별 수익 곡선/리뷰 프로파일. 없으면 bOutSuccess=false + 기본값.
    UFUNCTION(BlueprintCallable, Category = "Project")
    FIndustryProfileRow GetIndustryProfile(ECompanyType Industry, bool& bOutSuccess) const;

    // (산업, 장르, 소재) 일치하는 기존 프로젝트 행들의 ProjectName 중 하나. 없으면 빈 FText.
    UFUNCTION(BlueprintCallable, Category = "Project")
    FText PickProjectName(ECompanyType Industry, FName Genre, FName Material) const;

    // 해당 산업의 모든 장르 정의(잠금 포함) — 착수 1단계 그리드(잠긴 장르도 흐리게 노출)용. UnlockTier↑·Complexity↑ 정렬.
    UFUNCTION(BlueprintCallable, Category = "Project")
    TArray<FProjectGenreRow> GetGenresForIndustry(ECompanyType Industry) const;

    // 산업별 티어 랭크 칭호 (포트폴리오/도감 헤더). 매핑 없으면 빈 FText (데이터주도 — 코드 폴백 금지).
    UFUNCTION(BlueprintCallable, Category = "Project")
    FText GetTierRankTitle(ECompanyType Industry, int32 Tier) const;

    // 산업별 비평가 4명 표시명 (리뷰 /40). 매핑 없으면 빈 배열 (DT 단일 진실 — 코드 폴백 금지).
    UFUNCTION(BlueprintCallable, Category = "Project")
    TArray<FText> GetCriticNames(ECompanyType Industry) const;

    // 비평가별 관심 직능 (CriticNFocus 파싱). [i]=비평가 i — 빈 배열=전체 평가. 산업 매핑 없으면 통째 빈 결과.
    TArray<TArray<EProductionDiscipline>> GetCriticFocus(ECompanyType Industry) const;

    // 통합 리뷰 코멘트 — Slot/Band/Context 필터 → 산업 1행 보장 + 셔플 → 토큰 치환.
    // 풀이 비면 빈 결과 + Warning (코드 폴백 금지 — UI는 빈 카드 Collapsed).
    void GetReviewComments(FName CommentSlot, ECompanyType Industry, FName Band,
        const TSet<FName>& ActiveContexts, int32 Count, const FReviewTokenValues& Tokens,
        TArray<FText>& OutNicks, TArray<FText>& OutComments) const;

    // 무역 주문서 밸런스 (단일 row "Default" 캐시본)
    UFUNCTION(BlueprintPure, Category = "Balance")
    const FTradeOrderBalanceData& GetTradeOrderBalance() const { return TradeOrderBalanceCache; }

    // Market Balance — 시장 성장 곡선 (단일 row 캐시)
    const FMarketBalanceData& GetMarketBalance() const { return MarketBalanceCache; }

    bool GetInstantFinishBalance(FName FacilityType, FInstantFinishBalanceTable& OutData) const;
    bool GetAccelerationTicket(FAccelerationTicketTable& OutData) const;

    // Department Display Name (산업별 부서 표시명)
    // 매핑 없으면 게임 기본값으로 폴백 (DepartmentToString)
    UFUNCTION(BlueprintPure, Category = "Department")
    FText GetDepartmentDisplayName(ECompanyType CompanyType, EEmployeeDepartment Department) const;

    // Quality Grade Label (산업별 품질 등급 한국어 라벨)
    // 예: (Game, S) → "명작", (Electronics, S) → "프리미엄"
    // 매핑 없으면 빈 FText 반환 (DT 단일 진실 — 호출부에서 IsEmpty() 체크 후 알파벳 폴백 가능)
    UFUNCTION(BlueprintPure, Category = "QualityGrade")
    FText GetQualityGradeLabel(ECompanyType CompanyType, EQualityGrade Grade) const;

    UFUNCTION(BlueprintCallable, Category = "QualityGrade")
    bool GetQualityGradeDisplayData(ECompanyType CompanyType, EQualityGrade Grade, FQualityGradeDisplayRow& OutData) const;

    // Employee Potential / Additional Option 한국어 라벨
    UFUNCTION(BlueprintPure, Category = "Employee")
    FText GetPotentialOptionDisplayName(EPotentialOptionType OptionType) const;

    UFUNCTION(BlueprintPure, Category = "Employee")
    FText GetAdditionalOptionDisplayName(EAdditionalOptionType OptionType) const;

    // Trade Order Tier Label / Color (긴급/VIP/일반)
    UFUNCTION(BlueprintPure, Category = "TradeOrder")
    bool GetTradeOrderTierDisplay(ETradeOrderTier Tier, FText& OutLabel, FLinearColor& OutColor) const;

    // Step Display Name (산업 × variant × step → 표시명)
    // 1) {CompanyType}_{Variant} 우선 lookup
    // 2) {CompanyType} 단독 lookup (variant 폴백)
    // 3) 매핑 없으면 빈 FText 반환 (DT 단일 진실)
    UFUNCTION(BlueprintCallable, Category = "StepDisplay")
    FText GetStepDisplayName(ECompanyType CompanyType, FName VariantKey, int32 StepNumber) const;

    /** 산업별 직능 표시명. SlotIndex = EProductionDiscipline(0~5). 매핑 없으면 빈 FText + Warning. */
    FText GetDisciplineDisplayName(ECompanyType CompanyType, int32 SlotIndex) const;

    // UI VFX 텍스처 레지스트리 (DT_UIVFXTexture) — 키로 연출 텍스처/크기/틴트 조회
    UFUNCTION(BlueprintCallable, Category = "UIVFX")
    bool GetUIVFXTexRow(FName Key, FUIVFXTexRow& OutRow) const;

    // 공통 셸/헤더 팔레트. CDO 조회는 디자이너용 DT 원본, 플레이 인스턴스는 초기화한 캐시를 사용한다.
    UFUNCTION(BlueprintCallable, Category = "UI|Panel Theme")
    bool GetPanelThemeRow(FName Key, FPanelThemeRow& OutRow) const;

    // 출시 평점 판정 밴드 표시(라벨/색). Key = Low/Mid/High. 없으면 false + Warning (UI 는 기본 흰색/빈 라벨)
    bool GetLaunchLootBand(FName Key, struct FLaunchLootBandRow& OutRow) const;

    // 빈 Image 위젯에 DT 행(텍스처+ImageSize+틴트)을 브러시로 주입. 행 없거나 로드 실패 시 false (위젯은 빈 채 유지)
    UFUNCTION(BlueprintCallable, Category = "UIVFX")
    bool ApplyUIVFXTexture(FName Key, class UImage* Image) const;

    // 상점 상품 행 조회 (DT_ShopItem)
    UFUNCTION(BlueprintCallable, Category = "Shop")
    bool GetShopItemRow(FName RowName, FShopItemTable& OutRow) const;

    // 복사 없이 캐시 행을 가리킨다(카드마다 매번 부르는 판정용). 없으면 Warning 후 nullptr. 호출 범위 안에서만 쥘 것
    const FShopItemTable* FindShopItemRow(FName RowName) const;

    // EItemType → 아이콘 (DT_ShopItem 역참조). 못 찾으면 nullptr + bOutFound=false.
    UFUNCTION(BlueprintCallable, Category = "Shop")
    UTexture2D* GetItemIcon(EItemType ItemType, bool& bOutFound) const;

    // EItemType → 아이콘 리소스(IconMaterial 우선, 없으면 Icon 텍스처). 브러시엔 CGIconBrush::ApplyResource 로 적용.
    UFUNCTION(BlueprintCallable, Category = "Shop")
    UObject* GetItemIconResource(EItemType ItemType, bool& bOutFound) const;

    // EItemType → 상점 행(이름/아이콘/단가 등, DT_ShopItem 역참조). 첫 매치 반환. 없으면 false.
    UFUNCTION(BlueprintCallable, Category = "Shop")
    bool GetShopItemByItemType(EItemType ItemType, FShopItemTable& OutRow) const;

    // 탭별 진열 상품 RowName 목록 (해금된 아이템만, SortOrder 오름차순)
    UFUNCTION(BlueprintCallable, Category = "Shop")
    TArray<FName> GetShopItemRowsForTab(EShopTab Tab) const;

    // 탭의 상품 RowName 전부 (해금 여부 무관, 순서 무관) ― 기간 구매 횟수 리셋처럼 진열과 상관없이 모든 행을 다룰 때
    TArray<FName> GetAllShopItemRowsForTab(EShopTab Tab) const;

    // TableKey(Low/Mid/High)의 드랍 후보 목록. 없으면 nullptr
    const TArray<FLaunchLootTable>* GetLaunchLootEntries(FName TableKey) const;

    // Building Enhancement Definition — 회사 타입별 강화 슬롯 메타데이터 (아이콘, 이름, 설명, 카테고리, 정렬 순서 등)
    UFUNCTION(BlueprintCallable, Category = "Building Enhancement")
    bool GetEnhancementDefinition(EBuildingEnhancementType Type, FBuildingEnhancementDefinition& OutDef) const;

    // 회사 타입에 노출되어야 하는 강화 슬롯 목록 (공통 + 해당 산업 전용)
    // 정렬: FBuildingEnhancementDefinition.SortOrder 오름차순 (DT 단일 진실 원천)
    UFUNCTION(BlueprintCallable, Category = "Building Enhancement")
    TArray<FBuildingEnhancementDefinition> GetEnhancementsForCompanyType(ECompanyType CompanyType) const;

    // World Factory Upgrade Definition — 세계지도 국가 공장 강화 슬롯 메타데이터/밸런스
    UFUNCTION(BlueprintCallable, Category = "World Factory Upgrade")
    bool GetWorldFactoryUpgradeDefinition(EWorldFactoryUpgradeType Type, FWorldFactoryUpgradeDefinition& OutDef) const;

    // 정렬된 전체 강화 슬롯 목록 (SortOrder 오름차순)
    UFUNCTION(BlueprintCallable, Category = "World Factory Upgrade")
    TArray<FWorldFactoryUpgradeDefinition> GetAllWorldFactoryUpgradeDefinitions() const;

    // Mine Upgrade Definition — 세계지도 채광 강화 슬롯 메타데이터/밸런스
    UFUNCTION(BlueprintCallable, Category = "Mine Upgrade")
    bool GetMineUpgradeDefinition(EMineUpgradeType Type, FMineUpgradeDefinition& OutDef) const;

    // 정렬된 전체 채광 강화 슬롯 목록 (SortOrder 오름차순)
    UFUNCTION(BlueprintCallable, Category = "Mine Upgrade")
    TArray<FMineUpgradeDefinition> GetAllMineUpgradeDefinitions() const;

    // Factory Upgrade Definition — BrickFactory 강화 슬롯 메타데이터/밸런스
    UFUNCTION(BlueprintCallable, Category = "Factory Upgrade")
    bool GetFactoryUpgradeDefinition(EFactoryUpgradeType Type, FFactoryUpgradeDefinition& OutDef) const;

    // 정렬된 전체 Factory 강화 슬롯 목록 (SortOrder 오름차순)
    UFUNCTION(BlueprintCallable, Category = "Factory Upgrade")
    TArray<FFactoryUpgradeDefinition> GetAllFactoryUpgradeDefinitions() const;

    const FFactoryAppearanceRow* FindFactoryAppearance(int32 Level) const;

    // ========== Building Trait (BUILDING_TRAIT_SYSTEM v1.1) ==========

    // 특성 단건 조회 (TraitID = FName)
    UFUNCTION(BlueprintCallable, Category = "Building Trait")
    bool GetBuildingTraitData(FName TraitID, FBuildingTraitTableRow& OutRow) const;

    // 전체 특성 목록 (도감/가챠 풀 구성용)
    UFUNCTION(BlueprintCallable, Category = "Building Trait")
    TArray<FBuildingTraitTableRow> GetAllBuildingTraits() const;

    // 등급별 풀 (가챠 결과 등급별 랜덤 픽 시 사용)
    UFUNCTION(BlueprintCallable, Category = "Building Trait")
    TArray<FBuildingTraitTableRow> GetBuildingTraitsByRarity(ELootBoxRarity Rarity) const;

    // 분야별 풀 (도감 카테고리 탭, 합성 결과 풀 등)
    UFUNCTION(BlueprintCallable, Category = "Building Trait")
    TArray<FBuildingTraitTableRow> GetBuildingTraitsByCategory(EBuildingTraitCategory Category) const;

    // 세트 보너스 조회 (분야 + 요구 개수 2/3)
    UFUNCTION(BlueprintCallable, Category = "Building Trait")
    bool GetBuildingTraitSetBonus(EBuildingTraitCategory Category, int32 RequiredCount, FBuildingTraitSetBonus& OutRow) const;

    // 분야별 전체 세트 보너스 (보통 2개 — 2세트/3세트)
    UFUNCTION(BlueprintCallable, Category = "Building Trait")
    TArray<FBuildingTraitSetBonus> GetBuildingTraitSetBonusesByCategory(EBuildingTraitCategory Category) const;

    // ========== Event Choice Icon ==========

    // 이벤트 선택지 행동 아키타입 → 아이콘 텍스처 (없거나 로드 실패 시 nullptr)
    UFUNCTION(BlueprintCallable, Category = "Event Icon")
    UTexture2D* GetEventChoiceIcon(EChoiceArchetype Archetype) const;

    // ========== City Plot (도시 블록 부지) ==========

    // PlotId(=RowName)로 부지 데이터 조회. 없으면 bOk=false + 기본값 반환.
    UFUNCTION(BlueprintCallable, Category = "City Plot")
    FCityPlotData GetCityPlotData(FName PlotId, bool& bOk) const;

    // 등록된 모든 부지 PlotId 목록 (레벨 배치/시작 부지 초기화 순회용)
    UFUNCTION(BlueprintCallable, Category = "City Plot")
    void GetAllCityPlotRows(TArray<FName>& OutIds) const;

    // ========== City Map (도시 지도) ==========

    // 지도에 그릴 부지 사각형. 없으면 nullptr.
    const FCityMapPlotRow* GetCityMapPlot(FName PlotId) const;

    // SortOrder 오름차순(같으면 PlotId 사전순)
    void GetAllCityMapPlotIds(TArray<FName>& Out) const;

    // DA_CityMapConfig 가 없으면 nullptr
    const UCityMapConfig* GetCityMapConfig() const;

    // ========== City Dressing (도시 거리·빈 부지 소품) ==========

    // PresetId → SlotId 순으로 정렬된 전체 패치 슬롯. 누락 행/메시는 호출자가 fail-closed로 건너뛴다.
    UFUNCTION(BlueprintCallable, Category = "City Dressing")
    void GetAllCityDressingRows(TArray<FCityDressingData>& OutRows) const;

    // ========== City Company (도시 인수 — 스카이라인 가상회사) ==========

    // BuildingKey(BP_MB### 파싱값)로 회사 데이터 조회. 없으면 bOk=false + 기본값.
    UFUNCTION(BlueprintCallable, Category = "City Company")
    bool GetCityCompanyData(int32 BuildingKey, FCityCompanyData& OutData) const;

    // 업종 칩·글리프·색. 회사 행의 IndustryLabelKR 이 있으면 그 행이, 없으면 DT_CompanyInfo 가 정한다. 둘 다 없으면 false.
    bool GetCityCompanyIndustryLook(const FCityCompanyData& Company, FCityCompanyIndustryLook& OutLook) const;

private:
#if WITH_DEV_AUTOMATION_TESTS
    friend struct FGoalTableRowOrderTestAccessor;
    friend struct FGuideQuestTableTestAccessor;
#endif

    // UI Data
    UPROPERTY(EditDefaultsOnly, Category = "UI")
    UDataTable* WidgetDataTable = nullptr;

    UPROPERTY()
    UDataTable* TestProductionOrdersTable = nullptr;

    UPROPERTY()
    UDataTable* TestResourceScenariosTable = nullptr;

    UPROPERTY()
    UDataTable* DevProgressPresetTable = nullptr;

    UPROPERTY()
    UDataTable* DevPresetBuildingTable = nullptr;

    UPROPERTY()
    TMap<EWidgetType, TSubclassOf<UUserWidget>> WidgetTable;

    void InitializeWidgetTable();

    // BuildData EntityCard에서 사용하는 빌딩의 건설비용정보
    UPROPERTY(EditDefaultsOnly, Category = "BuildData")
    UDataTable* BuildableDataTable = nullptr;

    UPROPERTY()
    TMap<FName, FBuildableCardTable> BuildTable;

    void InitializeBuildableTable();

    // Interactable Data Tables
    UPROPERTY(EditAnywhere, Category = "Data Tables")
    UDataTable* InteractableDataTable; // FInteractableInfo를 사용하는 메인 테이블
    
    // 건물 자체의 정보 ex) Mesh등
    UPROPERTY(EditAnywhere, Category = "Data Tables")
    UDataTable* BuildingDataTable; // FBuildingData를 사용하는 테이블

    UPROPERTY()
    TMap<FName, FInteractableInfo> InteractableTable;
    
    UPROPERTY()
    TMap<FName, FBuildingData> BuildingTable;
    
    void InitializeInteractableTable();
    void InitializeBuildingTable();

    // Employee Name Data Tables
    UPROPERTY(EditAnywhere, Category = "Employee Names")
    UDataTable* LastNameDataTable = nullptr;

    UPROPERTY(EditAnywhere, Category = "Employee Names")
    UDataTable* FirstNameDataTable = nullptr;

    // Worker Cosmetic (AFunnyOfficeworker 외형). 로드는 생성자 ConstructorHelpers 단일 경로 — 에디터 할당 금지(프로젝트 DT 규칙).
    UPROPERTY()
    UDataTable* WorkerCosmeticDataTable = nullptr;

    UPROPERTY()
    TMap<FName, FWorkerCosmeticTable> WorkerCosmeticTableMap;

    // Funny Worker 3종. 로드는 생성자 ConstructorHelpers 단일 경로 — 에디터 할당 금지(프로젝트 DT 규칙).
    UPROPERTY()
    UDataTable* FunnyWorkerCosmeticDataTable = nullptr;

    UPROPERTY()
    UDataTable* FunnyPartPoolDataTable = nullptr;

    UPROPERTY()
    UDataTable* FunnyExpressionDataTable = nullptr;

    UPROPERTY()
    UDataTable* FunnyFaceStyleDataTable = nullptr;

    UPROPERTY()
    TArray<FFunnyFaceStyleTable> FunnyFaceStyles;

    UPROPERTY()
    TMap<FName, FFunnyWorkerCosmeticTable> FunnyWorkerCosmeticTableMap;

    // 배열 순서가 곧 외형이다 — 픽커가 인덱스를 뽑으므로 RowName 정렬로 실행 간 안정성을 고정한다.
    UPROPERTY()
    TArray<FFunnyPartPoolTable> FunnyPartPoolRows;

    UPROPERTY()
    TMap<FName, FFunnyPartPoolTable> FunnyPartRowsById;

    UPROPERTY()
    UDataTable* FunnyWardrobeDataTable = nullptr;

    // 카테고리별 (색, 가중치). 인덱스 = (int32)EFunnyWardrobeCategory.
    TArray<TArray<TPair<FLinearColor, int32>>> FunnyWardrobeRows;

    UPROPERTY()
    UDataTable* FunnyGarmentStyleDataTable = nullptr;

    TMap<FName, FFunnyGarmentStyleTable> FunnyGarmentStyles;

    TMap<EWorkerFaceExpression, FFunnyExpressionTable> FunnyExpressionMap;

    mutable TSet<EWorkerFaceExpression> WarnedMissingFaceExpressions;

    // Resource Data Table
    UPROPERTY(EditAnywhere, Category = "Resource")
    UDataTable* ResourceDataTable = nullptr;

    UPROPERTY()
    TMap<EResourceType, FResourceInfo> ResourceTable;

    // BuildingSkin Data Table
    UPROPERTY(EditAnywhere, Category = "BuildingSkin")
    UDataTable* BuildingSkinDataTable = nullptr;

    UPROPERTY()
    TMap<int32, FBuildingSkinData> BuildingSkinTable;

    // BuildingLight Data Table
    UPROPERTY(EditAnywhere, Category = "BuildingLight")
    UDataTable* BuildingLightDataTable = nullptr;

    UPROPERTY()
    TMap<int32, FBuildingLightData> BuildingLightTable;

    // Decoration Data Tables
    UPROPERTY(EditAnywhere, Category = "Decoration")
    UDataTable* DecorationCardDataTable = nullptr;

    UPROPERTY()
    UDataTable* DecorationCatalogDataTable = nullptr;

    UPROPERTY()
    TMap<FName, FDecorationCatalogRow> DecorationCatalog;

    UPROPERTY(EditAnywhere, Category = "Decoration")
    UDataTable* DecorationDataDataTable = nullptr;

    UPROPERTY()
    TMap<FName, FDecorationCardTable> DecorationCardTable;

    UPROPERTY()
    TMap<FName, FDecorationData> DecorationDataTable;

    // Workstation Data Tables
    UPROPERTY(EditAnywhere, Category = "Workstation")
    UDataTable* WorkstationCardDataTable = nullptr;

    UPROPERTY()
    TMap<FName, FWorkstationCardTable> WorkstationCardTable;

    UPROPERTY()
    UDataTable* WorkstationSetupLevelDataTable = nullptr;

    UPROPERTY()
    TMap<EComputerSetupLevel, FComputerSetupLevelData> WorkstationSetupLevelTable;

    UPROPERTY()
    UDataTable* WorkstationUpgradeDataTable = nullptr;

    UPROPERTY()
    TMap<EWorkstationUpgradeType, FWorkstationUpgradeDefinition> WorkstationUpgradeTable;

    // UI Icon Data Table
    UPROPERTY(EditAnywhere, Category = "UI Icon")
    UDataTable* UIIconDataTable = nullptr;

    UPROPERTY()
    TMap<FName, FUIIconData> UIIconTable;

    // Game Project Data Tables (산업별 6종 분리)
    // NOTE: 과거엔 Game 산업만 로드했으나, 모든 산업을 로드해야 TradeOrder/WorldMap 에서
    //       (CompanyType, ProjectIndex) 조합으로 정확한 프로젝트 이름 조회 가능.
    UPROPERTY(EditAnywhere, Category = "Project")
    UDataTable* GameProjectDataTable = nullptr;                 // Game 산업 (legacy 유지)

    UPROPERTY()
    UDataTable* ProjectDataTable_Electronics = nullptr;
    UPROPERTY()
    UDataTable* ProjectDataTable_Automobile = nullptr;
    UPROPERTY()
    UDataTable* ProjectDataTable_Semiconductor = nullptr;
    UPROPERTY()
    UDataTable* ProjectDataTable_Finance = nullptr;
    UPROPERTY()
    UDataTable* ProjectDataTable_IT = nullptr;

    // Legacy: Game 산업만 ProjectIndex 키로 캐싱 (Office 기존 호출부 호환)
    UPROPERTY()
    TMap<int32, FProjectData> GameProjectTable;

    // Unified: (CompanyType, ProjectIndex) → FProjectData, 6개 산업 모두 포함
    // Key = FIntPoint(static_cast<int32>(CompanyType), ProjectIndex)
    UPROPERTY()
    TMap<FIntPoint, FProjectData> AllProjectTable;

    // AllProjectTable 의 산업별 목록(ProjectIndex 오름차순). 같은 초기화에서 만든다.
    // UHT는 중첩 컨테이너를 반영하지 못한다. 값은 UObject 강참조가 없는 행이다.
    TMap<ECompanyType, TArray<FProjectData>> ProjectsByCompanyType;

    // ===== GDS Core Loop 데이터층 (착수 발견형) =====

    // Project Genre (산업별 장르 정의: 복잡도/해금 티어)
    UPROPERTY()
    UDataTable* ProjectGenreDataTable = nullptr;

    UPROPERTY()
    TArray<FProjectGenreRow> ProjectGenreRows;

    void InitializeProjectGenreTable();

    // Tier Rank Title (산업별 티어 랭크 칭호)
    UPROPERTY()
    UDataTable* TierRankTitleDataTable = nullptr;

    UPROPERTY()
    TArray<FTierRankTitleRow> TierRankTitleRows;

    void InitializeTierRankTitleTable();

    // Industry Profile (산업별 수익 곡선/리뷰 계수). Key = ECompanyType.
    UPROPERTY()
    UDataTable* IndustryProfileDataTable = nullptr;

    UPROPERTY()
    TMap<ECompanyType, FIndustryProfileRow> IndustryProfileMap;

    void InitializeIndustryProfileTable();

    // Critic Display (산업별 비평가 4명 표시명 — 리뷰 /40)
    UPROPERTY()
    UDataTable* CriticDisplayDataTable = nullptr;

    UPROPERTY()
    TMap<ECompanyType, FCriticDisplayRow> CriticDisplayMap;

    void InitializeCriticDisplayTable();

    // Review Comment (통합 리뷰/실패 코멘트 풀 — specs/2026-08-02)
    UPROPERTY()
    UDataTable* ReviewCommentDataTable = nullptr;

    UPROPERTY()
    TArray<FReviewCommentRow> ReviewCommentRows;

    void InitializeReviewCommentTable();

    static FString ApplyReviewTokens(const FString& In, const FReviewTokenValues& Tokens);

    // Trade Order 밸런스 — 단일 row 직접 캐시
    UPROPERTY()
    UDataTable* TradeOrderBalanceDataTable = nullptr;

    UPROPERTY()
    FTradeOrderBalanceData TradeOrderBalanceCache;

    // Market Balance — 단일 row 직접 캐시
    UPROPERTY()
    UDataTable* MarketBalanceDataTable = nullptr;

    UPROPERTY()
    FMarketBalanceData MarketBalanceCache;

    UPROPERTY()
    UDataTable* InstantFinishBalanceDataTable = nullptr;

    UPROPERTY()
    UDataTable* AccelerationTicketDataTable = nullptr;

    TOptional<FAccelerationTicketTable> AccelerationTicketCache;

    UPROPERTY()
    TMap<FName, FInstantFinishBalanceTable> InstantFinishBalanceCache;

    // Tier Unlock Data Table
    UPROPERTY(EditAnywhere, Category = "Tier Unlock")
    UDataTable* TierUnlockDataTable = nullptr;

    UPROPERTY()
    TMap<int32, FTierUnlockData> TierUnlockTable;

    // Country Info Data Table
    UPROPERTY(EditAnywhere, Category = "Country")
    UDataTable* CountryInfoDataTable = nullptr;

    UPROPERTY()
    TMap<ECountryType, FCountryInfoTable> CountryInfoTable;

    // Mission Data Table (미션 체인 정의)
    UPROPERTY()
    UDataTable* MissionDataTable = nullptr;

    UPROPERTY()
    TMap<FName, FMissionTable> MissionTable;

    UPROPERTY()
    TObjectPtr<UDataTable> GoalDataTable = nullptr;
    TMap<FName, FGoalTable> GoalDataMap;
    TArray<FName> GoalRowOrder;
    void InitializeGoalTable();

    UPROPERTY()
    TObjectPtr<UDataTable> QuestDataTable = nullptr;
    TMap<FName, FQuestTable> QuestDataMap;
    TArray<FName> QuestRowOrder;
    void InitializeQuestTables();

    UPROPERTY()
    TObjectPtr<UDataTable> BusinessTripCardDataTable = nullptr;
    UPROPERTY()
    TObjectPtr<UDataTable> CompanyFeatureUnlockDataTable = nullptr;
    TMap<FName, FCompanyFeatureUnlockTable> CompanyFeatureUnlockMap;
    TMap<FName, FBusinessTripCardTable> BusinessTripCardMap;
    TArray<FName> BusinessTripCardOrder;

    UPROPERTY()
    TObjectPtr<UDataTable> SideDungeonLootDataTable = nullptr;
    TMap<FName, TArray<FSideDungeonLootRow>> SideDungeonLootMap;

    UPROPERTY()
    TObjectPtr<UDataTable> TrainingCourseDataTable = nullptr;
    TArray<FTrainingCourseRow> TrainingCourseBands;   // MinCourse 오름차순

    UPROPERTY()
    TObjectPtr<UDataTable> TrainingTopicDataTable = nullptr;
    // UHT는 중첩 컨테이너를 반영하지 못한다. 값은 UObject 참조가 없는 행이다.
    TMap<ECompanyType, TArray<FTrainingTopicRow>> TrainingTopicsByCompany;

    UPROPERTY()
    TObjectPtr<UDataTable> SkylineFloorDataTable = nullptr;
    TArray<FSkylineFloorRow> SkylineFloorBands;       // MinFloor 오름차순

    UPROPERTY()
    TObjectPtr<UDataTable> SkylineTowerDataTable = nullptr;
    TMap<FName, FSkylineTowerRow> SkylineTowers;
    TArray<FName> SkylineTowerOrder;                  // SortOrder 오름차순

    UPROPERTY()
    TObjectPtr<UDataTable> SkylineTenantDataTable = nullptr;
    TMap<FName, FSkylineTenantRow> SkylineTenants;
    TArray<FName> SkylineTenantOrder;                 // DT 행 순서

    friend struct FSkylineTableTestAccessor;
    friend struct FSkylineSubsystemTestAccessor;

    void InitializeSideContentTables();

    UPROPERTY()
    TObjectPtr<UDataTable> AttendanceDataTable = nullptr;
    TMap<int32, FAttendanceTable> AttendanceRows;
    void InitializeAttendanceTable();

    UPROPERTY()
    TObjectPtr<UDataTable> LiveOpsEventDataTable = nullptr;
    UPROPERTY()
    TObjectPtr<UDataTable> LiveOpsNoticeDataTable = nullptr;
    UPROPERTY()
    TObjectPtr<UDataTable> LiveOpsMailDataTable = nullptr;
    TArray<FLiveOpsEventDef> LiveOpsEvents;
    TArray<FLiveOpsNoticeDef> LiveOpsNotices;
    TArray<FLiveOpsMailDef> LiveOpsMails;
    void InitializeLiveOpsTables();

    UPROPERTY()
    TObjectPtr<UDataTable> PanelIntroDataTable = nullptr;
    // PanelKey → 스텝 배열(StepIndex 오름차순). 행 하나가 스텝 하나라 여기서 묶어 정렬해 둔다
    TMap<FName, TArray<FPanelIntroTable>> PanelIntroMap;
    void InitializePanelIntroTable();

    UPROPERTY()
    TObjectPtr<UDataTable> HelpDataTable = nullptr;
    TMap<FName, FHelpTable> HelpMap;
    void InitializeHelpTable();

    UPROPERTY()
    TObjectPtr<UDataTable> CloudErrorTextDataTable = nullptr;
    TMap<FName, FText> CloudErrorTextMap;
    void InitializeCloudErrorTextTable();

    UPROPERTY()
    TObjectPtr<UDataTable> LoadingTipDataTable = nullptr;
    // TMap 이 아니라 배열 ― 가중 추첨은 순서 있는 전수 순회가 필요하다
    TArray<FLoadingTipTable> LoadingTipRows;
    void InitializeLoadingTipTable();

    // Country Demand Data Table (Row Name = "{Country}_{Industry}")
    UPROPERTY()
    UDataTable* CountryDemandDataTable = nullptr;

    // Cached: FIntPoint(Country int, Industry int) → Demand row
    UPROPERTY()
    TMap<FIntPoint, FCountryDemandTable> CountryDemandTable;

    // Country MarketRole Data Table (Row Name = "{Country}_{Industry}") — 판매 모달 라벨 전용
    UPROPERTY()
    UDataTable* CountryMarketRoleDataTable = nullptr;

    UPROPERTY()
    TMap<FIntPoint, FCountryMarketRoleTable> CountryMarketRoleTable;

    // Company Info Data Table (산업 메타: 아이콘, 표시명, 강조색)
    UPROPERTY()
    UDataTable* CompanyInfoDataTable = nullptr;

    UPROPERTY()
    TMap<ECompanyType, FCompanyInfoTable> CompanyInfoTable;

    void InitializeCompanyInfoTable();

    // Department Display Name Data Table (산업 × 부서 → 표시명)
    UPROPERTY(EditAnywhere, Category = "Department")
    UDataTable* DepartmentDisplayDataTable = nullptr;

    // 캐시: Key = FIntPoint(CompanyType, Department)
    UPROPERTY()
    TMap<FIntPoint, FText> DepartmentDisplayMap;

    // Quality Grade Display Data Table (산업 × 품질등급 → 한국어 라벨)
    UPROPERTY(EditAnywhere, Category = "QualityGrade")
    UDataTable* QualityGradeDisplayDataTable = nullptr;

    // 캐시: Key = FIntPoint(CompanyType, Grade)
    UPROPERTY()
    TMap<FIntPoint, FQualityGradeDisplayRow> QualityGradeDisplayMap;

    // Employee Potential Option Display Data Table
    UPROPERTY(EditAnywhere, Category = "Employee")
    UDataTable* PotentialOptionDisplayDataTable = nullptr;

    UPROPERTY()
    TMap<EPotentialOptionType, FText> PotentialOptionDisplayMap;

    // Employee Additional Option Display Data Table
    UPROPERTY(EditAnywhere, Category = "Employee")
    UDataTable* AdditionalOptionDisplayDataTable = nullptr;

    UPROPERTY()
    TMap<EAdditionalOptionType, FText> AdditionalOptionDisplayMap;

    // Trade Order Tier Display Data Table
    UPROPERTY(EditAnywhere, Category = "TradeOrder")
    UDataTable* TradeOrderTierDisplayDataTable = nullptr;

    UPROPERTY()
    TMap<ETradeOrderTier, FTradeOrderTierDisplayRow> TradeOrderTierDisplayMap;

    // Step Display Name Data Table (산업 × variant × step → 표시명)
    UPROPERTY(EditAnywhere, Category = "StepDisplay")
    UDataTable* StepDisplayNameDataTable = nullptr;

    // 캐시: Key = RowName ("Game", "Finance_예적금" 등 — 변형 행은 {산업}_{VariantKey})
    UPROPERTY()
    TMap<FName, FStepDisplayNameRow> StepDisplayNameMap;

    // Discipline Display Data Table (산업 → 6직능 슬롯 표시명)
    UPROPERTY()
    UDataTable* DisciplineDisplayDataTable = nullptr;

    // 캐시: Key = ECompanyType (Game/Finance/IT 3종 — 제조는 의도적 미시드, miss = 빈 FText)
    UPROPERTY()
    TMap<ECompanyType, FDisciplineDisplayRow> DisciplineDisplayMap;

    // UI VFX 텍스처 레지스트리 DataTable (DT 단일 진실: 연출 텍스처/크기/틴트)
    UPROPERTY()
    UDataTable* UIVFXTexDataTable = nullptr;

    UPROPERTY()
    TMap<FName, FUIVFXTexRow> UIVFXTexMap;

    UPROPERTY()
    TObjectPtr<UDataTable> PanelThemeDataTable = nullptr;

    UPROPERTY()
    TMap<FName, FPanelThemeRow> PanelThemeMap;

    void InitializePanelThemeTable();

    // 출시 평점 판정 밴드 표시 DataTable (DT 단일 진실: 라벨/색)
    UPROPERTY()
    UDataTable* LaunchLootBandDataTable = nullptr;

    TMap<FName, FLaunchLootBandRow> LaunchLootBandMap;

    // 상점 상품 DataTable (DT 단일 진실: 탭/품목/가격/한도)
    UPROPERTY()
    UDataTable* ShopItemDataTable = nullptr;

    UPROPERTY()
    TMap<FName, FShopItemTable> ShopItemMap;

    void InitializeShopItemTable();
    friend struct FShopUnlockTableTestAccessor;

    // 출시 전리품 드랍 DataTable (TableKey별 엔트리 캐시)
    UPROPERTY()
    UDataTable* LaunchLootDataTable = nullptr;

    // UPROPERTY 불가 — UHT 는 중첩 컨테이너(TMap 값이 TArray)를 지원하지 않는다. FLaunchLootTable 은 UObject 참조가 없어 GC 문제도 없음
    TMap<FName, TArray<FLaunchLootTable>> LaunchLootMap;

    void InitializeLaunchLootTable();

    // Building Enhancement Definition DataTable (DT 단일 진실: 슬롯 메타데이터)
    UPROPERTY()
    UDataTable* BuildingEnhancementDefinitionDataTable = nullptr;

    UPROPERTY()
    TMap<EBuildingEnhancementType, FBuildingEnhancementDefinition> EnhancementDefinitionTable;

    void InitializeBuildingEnhancementDefinitionTable();

    // World Factory Upgrade Definition DataTable (DT 단일 진실: 세계지도 공장 강화 슬롯)
    UPROPERTY()
    UDataTable* WorldFactoryUpgradeDefinitionDataTable = nullptr;

    UPROPERTY()
    TMap<EWorldFactoryUpgradeType, FWorldFactoryUpgradeDefinition> WorldFactoryUpgradeDefinitionTable;

    void InitializeWorldFactoryUpgradeDefinitionTable();

    // Mine Upgrade Definition DataTable (DT 단일 진실: 세계지도 채광 강화 슬롯)
    UPROPERTY()
    UDataTable* MineUpgradeDefinitionDataTable = nullptr;

    UPROPERTY()
    TMap<EMineUpgradeType, FMineUpgradeDefinition> MineUpgradeDefinitionTable;

    void InitializeMineUpgradeDefinitionTable();

    // Factory Upgrade Definition DataTable (DT 단일 진실: BrickFactory 강화 슬롯)
    UPROPERTY()
    UDataTable* FactoryUpgradeDefinitionDataTable = nullptr;

    UPROPERTY()
    TMap<EFactoryUpgradeType, FFactoryUpgradeDefinition> FactoryUpgradeDefinitionTable;

    void InitializeFactoryUpgradeDefinitionTable();

    UPROPERTY()
    TObjectPtr<UDataTable> FactoryAppearanceDataTable = nullptr;

    UPROPERTY()
    TMap<int32, FFactoryAppearanceRow> FactoryAppearanceTable;

    void InitializeFactoryAppearanceTable();

    // Building Trait DataTables
    UPROPERTY()
    UDataTable* BuildingTraitDataTable = nullptr;

    UPROPERTY()
    TMap<FName, FBuildingTraitTableRow> BuildingTraitTable;

    UPROPERTY()
    UDataTable* BuildingTraitSetBonusDataTable = nullptr;

    // 세트 보너스는 (Category, RequiredCount) 키 — FIntPoint 로 캐시
    UPROPERTY()
    TMap<FIntPoint, FBuildingTraitSetBonus> BuildingTraitSetBonusTableMap;

    void InitializeBuildingTraitTable();
    void InitializeBuildingTraitSetBonusTable();

    // Office Starter Preset DataTables
    UPROPERTY()
    UDataTable* OfficeStarterPresetDataTable = nullptr;

    UPROPERTY()
    TMap<FName, FOfficeStarterPresetRow> OfficeStarterPresetTable;

    void InitializeOfficeStarterPresetTable();

    // Event Choice Icon DataTable (행동 아키타입 → 아이콘)
    UPROPERTY()
    UDataTable* EventChoiceIconDataTable = nullptr;

    UPROPERTY()
    TMap<EChoiceArchetype, TSoftObjectPtr<UTexture2D>> EventChoiceIconMap;

    void InitializeEventChoiceIconTable();

    // City Plot DataTable (도시 블록 부지: 가격/수용량/식별)
    UPROPERTY()
    UDataTable* CityPlotDataTable = nullptr;

    UPROPERTY()
    TMap<FName, FCityPlotData> CityPlotMap;

    void InitializeCityPlotTable();

    // City Map DataTable (지도 위 부지 사각형) + 지도 설정 DataAsset
    UPROPERTY()
    UDataTable* CityMapPlotDataTable = nullptr;

    UPROPERTY()
    TMap<FName, FCityMapPlotRow> CityMapPlotMap;

    UPROPERTY()
    TObjectPtr<UCityMapConfig> CityMapConfig = nullptr;

    void InitializeCityMapTables();

    // City Dressing DataTable (빈 부지 패치 슬롯). 직렬화된 Mesh 소프트 참조는 쿠커가 따라간다.
    UPROPERTY()
    UDataTable* CityDressingDataTable = nullptr;

    UPROPERTY()
    TMap<FName, FCityDressingData> CityDressingMap;

    void InitializeCityDressingTable();

    // City Company DataTable (도시 인수 — 스카이라인 가상회사). Key = BuildingKey(int32).
    UPROPERTY()
    UDataTable* CityCompanyDataTable = nullptr;

    UPROPERTY()
    TMap<int32, FCityCompanyData> CityCompanyMap;

    void InitializeCityCompanyTable();

    UPROPERTY()
    UDataTable* IndustryMoodPaletteDataTable = nullptr;

    UPROPERTY()
    TMap<FName, FIndustryMoodPaletteRow> IndustryMoodPaletteTable;

    void InitializeIndustryMoodPaletteTable();

    // VFX Data Table
    UPROPERTY(EditAnywhere, Category = "VFX")
    UDataTable* VFXDataTable = nullptr;

    UPROPERTY()
    TMap<EVFXType, FVFXTableRow> VFXTable;

    // HQ Level Data Table
    UPROPERTY()
    UDataTable* HQLevelDataTable = nullptr;

    UPROPERTY()
    TMap<int32, FHQLevelData> HQLevelTable;

    // Menu Unlock Data Table
    UPROPERTY()
    UDataTable* MenuUnlockDataTable = nullptr;

    UPROPERTY()
    TMap<FName, FMenuUnlockData> MenuUnlockTable;

    // 해금 행을 전제하는 아이템의 행 누락 경고는 아이템마다 한 번만 찍는다(상점 갱신·자동 재출시 틱이 매번 묻는다)
    mutable TSet<EItemType> MissingUnlockRowWarned;

    // Profile Image Data Table
    UPROPERTY()
    UDataTable* ProfileImageDataTable = nullptr;

    UPROPERTY()
    TMap<int32, FProfileImageData> ProfileImageTable;

    // Product Recipe Data Tables (제조업 타입별 분리)
    UPROPERTY()
    UDataTable* RecipeDataTable_Electronics = nullptr;

    UPROPERTY()
    UDataTable* RecipeDataTable_Automobile = nullptr;

    UPROPERTY()
    UDataTable* RecipeDataTable_Semiconductor = nullptr;

    // 캐시: Key = ProjectIndex (1~100)
    UPROPERTY()
    TMap<int32, FProductRecipeTable> RecipeTable_Electronics;

    UPROPERTY()
    TMap<int32, FProductRecipeTable> RecipeTable_Automobile;

    UPROPERTY()
    TMap<int32, FProductRecipeTable> RecipeTable_Semiconductor;

    void InitializeRecipeTable_Electronics();
    void InitializeRecipeTable_Automobile();
    void InitializeRecipeTable_Semiconductor();

    // 초기화 함수들
    void InitializeWorkerCosmeticTable();
    void InitializeFunnyTables();
    void InitializeResourceTable();
    void InitializeBuildingSkinTable();
    void InitializeBuildingLightTable();
    void InitializeDecorationCardTable();
    void InitializeDecorationCatalog();
    void InitializeDecorationDataTable();
    void InitializeWorkstationCardTable();
    void InitializeWorkstationSetupLevelTable();
    void InitializeWorkstationUpgradeTable();
    void InitializeUIIconTable();
    void InitializeGameProjectTable();
    void InitializeTradeOrderBalanceTable();
    void InitializeMarketBalanceTable();
    void InitializeInstantFinishBalanceTable();
    void InitializeAccelerationTicketTable();
    void InitializeVFXTable();
    void InitializeTierUnlockTable();
    void InitializeCountryInfoTable();
    void InitializeMissionTable();
    void InitializeCountryDemandTable();
    void InitializeCountryMarketRoleTable();
    void InitializeDepartmentDisplayTable();
    void InitializeQualityGradeDisplayTable();
    void InitializeEmployeePotentialDisplayTables();
    void InitializeTradeOrderTierDisplayTable();
    void InitializeStepDisplayNameTable();
    void InitializeDisciplineDisplayTable();
    void InitializeUIVFXTexTable();
    void InitializeLaunchLootBandTable();
    void InitializeHQLevelTable();
    void InitializeMenuUnlockTable();
    void InitializeProfileImageTable();

    UPROPERTY() UDataTable* EmployeeEquipmentDefinitionDataTable = nullptr;
    UPROPERTY() TMap<FName, FEmployeeEquipmentDefinitionRow> EmployeeEquipmentDefinitions;
    UPROPERTY() UDataTable* EmployeeEquipmentEffectDataTable = nullptr;
    UPROPERTY() TMap<FName, FEmployeeEquipmentEffectRow> EmployeeEquipmentEffects;
    UPROPERTY() UDataTable* EmployeeEquipmentAppearanceDataTable = nullptr;
    UPROPERTY() TMap<FName, FEmployeeEquipmentAppearanceRow> EmployeeEquipmentAppearances;
    UPROPERTY() UDataTable* EmployeeEquipmentGradeDataTable = nullptr;
    UPROPERTY() TMap<FName, FEmployeeEquipmentGradeRow> EmployeeEquipmentGrades;
    UPROPERTY() UDataTable* EmployeeEquipmentSlotDataTable = nullptr;
    UPROPERTY() TMap<FName, FEmployeeEquipmentSlotRow> EmployeeEquipmentSlots;
    UPROPERTY() UDataTable* EmployeeEquipmentBannerDataTable = nullptr;
    UPROPERTY() TMap<FName, FEmployeeEquipmentBannerRow> EmployeeEquipmentBanners;
    UPROPERTY() UDataTable* EmployeeEquipmentEconomyDataTable = nullptr;
    UPROPERTY() TMap<FName, FEmployeeEquipmentEconomyRow> EmployeeEquipmentEconomies;
    void InitializeEmployeeEquipmentTables();

    friend struct FGachaBoxVisualTableTestAccessor;
    UPROPERTY() TObjectPtr<UDataTable> GachaBoxVisualDataTable = nullptr;
    UPROPERTY() TMap<EGachaBoxType, FGachaBoxVisualRow> GachaBoxVisualTable;
    void InitializeGachaBoxVisualTable();
    friend struct FGachaIconBoundsTableTestAccessor;
    UPROPERTY() TObjectPtr<UDataTable> GachaIconBoundsDataTable = nullptr;
    UPROPERTY() TMap<FSoftObjectPath, FGachaIconBoundsRow> GachaIconBoundsTable;
    void InitializeGachaIconBoundsTable();

    friend struct FGachaOddsTableTestAccessor;
    UPROPERTY() TObjectPtr<UDataTable> GachaRarityOddsDataTable = nullptr;
    UPROPERTY() TMap<FName, FGachaRarityOddsRow> GachaRarityOdds;
    UPROPERTY() TObjectPtr<UDataTable> GachaPityRuleDataTable = nullptr;
    UPROPERTY() TMap<FName, FGachaPityRuleRow> GachaPityRules;
    void InitializeGachaOddsTables();

};
