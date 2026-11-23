// Fill out your copyright notice in the Description page of Project Settings.


#include "Manager/TableManagerSubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Entity/Officeworker/FunnyPartPicker.h"  // GetFunnyPartPool 의 성별 필터
#include "Engine/Engine.h"
#include "Table/WidgetDataTable.h"
#include "Table/ConstructionCost.h"
#include "Data/AttendanceRules.h"  // 출석 행 검증의 CycleLength
#include "Data/ItemUnlockRules.h"
#include "Global/KoreanJosa.h"  // 리뷰 코멘트 토큰 뒤 조사 교정
#include "Blueprint/UserWidget.h"
#include "Engine/AssetManager.h"
#include "Misc/PackageName.h"

#include "Table/BuildingData.h"
#include "Table/InteractableInfo.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"
#include "Enum/ProjectStepType.h"
#include "Core/CGGameInstance.h"

namespace
{
    // GetRowMap 의 원시 행 포인터를 RowType 으로 해석해도 되는지 확인한다.
    // FindRow 와 같은 기준(IsChildOf)이라 파생 행 구조체는 통과하고, 다른 구조체면 Error 를 남기고 거절한다.
    template <typename RowType>
    bool TableManagerRowStructMatches(const UDataTable* DataTable, const TCHAR* TableLabel)
    {
        const UScriptStruct* Actual = DataTable ? DataTable->GetRowStruct() : nullptr;
        if (Actual && Actual->IsChildOf(RowType::StaticStruct()))
        {
            return true;
        }
        UE_LOG(LogTemp, Error, TEXT("[TableManager] %s 행 구조체 불일치 (기대=%s, 실제=%s) ― 테이블을 비운 채로 둔다"),
            TableLabel, *RowType::StaticStruct()->GetName(), Actual ? *Actual->GetName() : TEXT("None"));
        return false;
    }
}

UTableManagerSubsystem::UTableManagerSubsystem()
{
    static ConstructorHelpers::FObjectFinder<UDataTable> EquipmentDefinitionFinder(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_EmployeeEquipmentDefinition.DT_EmployeeEquipmentDefinition'"));
    if (EquipmentDefinitionFinder.Succeeded()) EmployeeEquipmentDefinitionDataTable = EquipmentDefinitionFinder.Object;
    static ConstructorHelpers::FObjectFinder<UDataTable> EquipmentEffectFinder(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_EmployeeEquipmentEffect.DT_EmployeeEquipmentEffect'"));
    if (EquipmentEffectFinder.Succeeded()) EmployeeEquipmentEffectDataTable = EquipmentEffectFinder.Object;
    static ConstructorHelpers::FObjectFinder<UDataTable> EquipmentAppearanceFinder(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_EmployeeEquipmentAppearance.DT_EmployeeEquipmentAppearance'"));
    if (EquipmentAppearanceFinder.Succeeded()) EmployeeEquipmentAppearanceDataTable = EquipmentAppearanceFinder.Object;
    static ConstructorHelpers::FObjectFinder<UDataTable> EquipmentGradeFinder(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_EmployeeEquipmentGrade.DT_EmployeeEquipmentGrade'"));
    if (EquipmentGradeFinder.Succeeded()) EmployeeEquipmentGradeDataTable = EquipmentGradeFinder.Object;
    static ConstructorHelpers::FObjectFinder<UDataTable> EquipmentSlotFinder(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_EmployeeEquipmentSlot.DT_EmployeeEquipmentSlot'"));
    if (EquipmentSlotFinder.Succeeded()) EmployeeEquipmentSlotDataTable = EquipmentSlotFinder.Object;
    static ConstructorHelpers::FObjectFinder<UDataTable> EquipmentBannerFinder(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_EmployeeEquipmentBanner.DT_EmployeeEquipmentBanner'"));
    if (EquipmentBannerFinder.Succeeded()) EmployeeEquipmentBannerDataTable = EquipmentBannerFinder.Object;
    static ConstructorHelpers::FObjectFinder<UDataTable> EquipmentEconomyFinder(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_EmployeeEquipmentEconomy.DT_EmployeeEquipmentEconomy'"));
    if (EquipmentEconomyFinder.Succeeded()) EmployeeEquipmentEconomyDataTable = EquipmentEconomyFinder.Object;
    static ConstructorHelpers::FObjectFinder<UDataTable> DT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/UI/DT_WidgetClass.DT_WidgetClass'")
    );
    if (DT.Succeeded())
    {
        WidgetDataTable = DT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> UIVFXT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/UI/DT_UIVFXTexture.DT_UIVFXTexture'")
    );
    if (UIVFXT.Succeeded())
    {
        UIVFXTexDataTable = UIVFXT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> PanelThemeFinder(
        TEXT("DataTable'/Game/CompanyGrowth/Table/UI/DT_PanelTheme.DT_PanelTheme'"));
    if (PanelThemeFinder.Succeeded())
    {
        PanelThemeDataTable = PanelThemeFinder.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> LLBT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/DT_LaunchLootBand.DT_LaunchLootBand'")
    );
    if (LLBT.Succeeded())
    {
        LaunchLootBandDataTable = LLBT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> EVTICON(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Office/DT_EventChoiceIcon.DT_EventChoiceIcon'")
    );
    if (EVTICON.Succeeded())
    {
        EventChoiceIconDataTable = EVTICON.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> SHOPIT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Shop/DT_ShopItem.DT_ShopItem'")
    );
    if (SHOPIT.Succeeded())
    {
        ShopItemDataTable = SHOPIT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> LNCHLOOT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/DT_LaunchLoot.DT_LaunchLoot'")
    );
    if (LNCHLOOT.Succeeded())
    {
        LaunchLootDataTable = LNCHLOOT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> TPOT(
        TEXT("DataTable'/Game/CompanyGrowth/_Dev/Table/DT_TestProductionOrders.DT_TestProductionOrders'")
    );
    if (TPOT.Succeeded())
    {
        TestProductionOrdersTable = TPOT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> TRST(
        TEXT("DataTable'/Game/CompanyGrowth/_Dev/Table/DT_TestResourceScenarios.DT_TestResourceScenarios'")
    );
    if (TRST.Succeeded())
    {
        TestResourceScenariosTable = TRST.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> DPPT(
        TEXT("DataTable'/Game/CompanyGrowth/_Dev/Table/DT_DevProgressPreset.DT_DevProgressPreset'")
    );
    if (DPPT.Succeeded())
    {
        DevProgressPresetTable = DPPT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> DPBT(
        TEXT("DataTable'/Game/CompanyGrowth/_Dev/Table/DT_DevPresetBuilding.DT_DevPresetBuilding'")
    );
    if (DPBT.Succeeded())
    {
        DevPresetBuildingTable = DPBT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> BT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Building/BuildableTable.BuildableTable'")
    );
    if (BT.Succeeded())
    {
        BuildableDataTable = BT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> GIDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Building/InteractableDataTable.InteractableDataTable'")
    );
    if (GIDT.Succeeded())
    {
        InteractableDataTable = GIDT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> BDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Building/BuildingDataTable.BuildingDataTable'")
    );
    if (BDT.Succeeded())
    {
        BuildingDataTable = BDT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> LNT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_LastNames.DT_LastNames'")
    );
    if (LNT.Succeeded())
    {
        LastNameDataTable = LNT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> FNT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_FirstNames.DT_FirstNames'")
    );
    if (FNT.Succeeded())
    {
        FirstNameDataTable = FNT.Object;
    }

    // Worker Cosmetic (스틱맨 직원 외형: 색 + 안경)
    static ConstructorHelpers::FObjectFinder<UDataTable> WrkCosmeticT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_WorkerCosmetic.DT_WorkerCosmetic'")
    );
    if (WrkCosmeticT.Succeeded())
    {
        WorkerCosmeticDataTable = WrkCosmeticT.Object;
    }

    // Funny Worker 3종. 에셋 미생성 상태에서는 Succeeded()==false 로 조용히 통과하고 접근자가 빈 결과를 준다.
    static ConstructorHelpers::FObjectFinder<UDataTable> FunnyCosT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_FunnyWorkerCosmetic.DT_FunnyWorkerCosmetic'")
    );
    if (FunnyCosT.Succeeded())
    {
        FunnyWorkerCosmeticDataTable = FunnyCosT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> FunnyPoolT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_FunnyPartPool.DT_FunnyPartPool'")
    );
    if (FunnyPoolT.Succeeded())
    {
        FunnyPartPoolDataTable = FunnyPoolT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> FunnyWardrobeT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_FunnyWardrobe.DT_FunnyWardrobe'")
    );
    if (FunnyWardrobeT.Succeeded())
    {
        FunnyWardrobeDataTable = FunnyWardrobeT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> FunnyGarmentT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_FunnyGarmentStyle.DT_FunnyGarmentStyle'")
    );
    if (FunnyGarmentT.Succeeded())
    {
        FunnyGarmentStyleDataTable = FunnyGarmentT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> FunnyExprT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_FunnyExpression.DT_FunnyExpression'")
    );
    if (FunnyExprT.Succeeded())
    {
        FunnyExpressionDataTable = FunnyExprT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> FunnyFaceStyleT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_FunnyFaceStyle.DT_FunnyFaceStyle'"));
    if (FunnyFaceStyleT.Succeeded())
    {
        FunnyFaceStyleDataTable = FunnyFaceStyleT.Object;
    }

    // Resource DataTable
    static ConstructorHelpers::FObjectFinder<UDataTable> RT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/DT_Resource.DT_Resource'")
    );
    if (RT.Succeeded())
    {
        ResourceDataTable = RT.Object;
    }

    // BuildingSkin DataTable
    static ConstructorHelpers::FObjectFinder<UDataTable> BST(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Building/DT_BuildingSkin.DT_BuildingSkin'")
    );
    if (BST.Succeeded())
    {
        BuildingSkinDataTable = BST.Object;
    }

    // BuildingLight DataTable
    static ConstructorHelpers::FObjectFinder<UDataTable> BLDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Building/DT_BuildingLight.DT_BuildingLight'")
    );
    if (BLDT.Succeeded())
    {
        BuildingLightDataTable = BLDT.Object;
    }

    // Decoration DataTables
    static ConstructorHelpers::FObjectFinder<UDataTable> CatalogDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Office/DT_DecorationCatalog.DT_DecorationCatalog'"));
    if (CatalogDT.Succeeded()) DecorationCatalogDataTable = CatalogDT.Object;

    static ConstructorHelpers::FObjectFinder<UDataTable> DCT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Office/DT_DecorationCard.DT_DecorationCard'")
    );
    if (DCT.Succeeded())
    {
        DecorationCardDataTable = DCT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> DecoDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Office/DT_DecorationData.DT_DecorationData'")
    );
    if (DecoDT.Succeeded())
    {
        DecorationDataDataTable = DecoDT.Object;
    }

    // Workstation DataTables
    static ConstructorHelpers::FObjectFinder<UDataTable> WCT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Office/DT_WorkstationCard.DT_WorkstationCard'")
    );
    if (WCT.Succeeded())
    {
        WorkstationCardDataTable = WCT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> WSLT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Office/DT_WorkstationSetupLevel.DT_WorkstationSetupLevel'")
    );
    if (WSLT.Succeeded())
    {
        WorkstationSetupLevelDataTable = WSLT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> WUT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Office/DT_WorkstationUpgrade.DT_WorkstationUpgrade'"));
    if (WUT.Succeeded()) WorkstationUpgradeDataTable = WUT.Object;

    // UIIcon DataTable
    static ConstructorHelpers::FObjectFinder<UDataTable> UIIT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/UI/DT_UIIcons.DT_UIIcons'")
    );
    if (UIIT.Succeeded())
    {
        UIIconDataTable = UIIT.Object;
    }

    // GameProject DataTable (산업별 6종)
    static ConstructorHelpers::FObjectFinder<UDataTable> GPT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/DT_Project_Game.DT_Project_Game'")
    );
    if (GPT.Succeeded())
    {
        GameProjectDataTable = GPT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> PHA(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/DT_Project_Electronics.DT_Project_Electronics'")
    );
    if (PHA.Succeeded()) { ProjectDataTable_Electronics = PHA.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> PAU(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/DT_Project_Automobile.DT_Project_Automobile'")
    );
    if (PAU.Succeeded()) { ProjectDataTable_Automobile = PAU.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> PSE(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/DT_Project_Semiconductor.DT_Project_Semiconductor'")
    );
    if (PSE.Succeeded()) { ProjectDataTable_Semiconductor = PSE.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> PFI(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/DT_Project_Finance.DT_Project_Finance'")
    );
    if (PFI.Succeeded()) { ProjectDataTable_Finance = PFI.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> PIT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/DT_Project_IT.DT_Project_IT'")
    );
    if (PIT.Succeeded()) { ProjectDataTable_IT = PIT.Object; }

    // GDS Core Loop 데이터층 (착수 발견형). 에셋 미생성 시 null 유지 — Init 에서 null 가드.
    static ConstructorHelpers::FObjectFinder<UDataTable> PGEN(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/DT_ProjectGenre.DT_ProjectGenre'")
    );
    if (PGEN.Succeeded()) { ProjectGenreDataTable = PGEN.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> TRT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/UI/DT_TierRankTitle.DT_TierRankTitle'")
    );
    if (TRT.Succeeded()) { TierRankTitleDataTable = TRT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> IPRF(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/DT_IndustryProfile.DT_IndustryProfile'")
    );
    if (IPRF.Succeeded()) { IndustryProfileDataTable = IPRF.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> CRIT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/DT_CriticDisplay.DT_CriticDisplay'")
    );
    if (CRIT.Succeeded()) { CriticDisplayDataTable = CRIT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> RVCM(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/DT_ReviewComment.DT_ReviewComment'")
    );
    if (RVCM.Succeeded()) { ReviewCommentDataTable = RVCM.Object; }

    // Trade Order Balance DataTable
    static ConstructorHelpers::FObjectFinder<UDataTable> TOB(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Balance/DT_TradeOrderBalance.DT_TradeOrderBalance'")
    );
    if (TOB.Succeeded()) { TradeOrderBalanceDataTable = TOB.Object; }

    // Market Balance DataTable (시장 성장 곡선)
    static ConstructorHelpers::FObjectFinder<UDataTable> MBT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Balance/DT_MarketBalance.DT_MarketBalance'")
    );
    if (MBT.Succeeded()) { MarketBalanceDataTable = MBT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> IFT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/WorldMap/DT_InstantFinishBalance.DT_InstantFinishBalance'")
    );
    if (IFT.Succeeded()) { InstantFinishBalanceDataTable = IFT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> AccelerationTicketTable(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Production/DT_AccelerationTicket.DT_AccelerationTicket'"));
    if (AccelerationTicketTable.Succeeded()) { AccelerationTicketDataTable = AccelerationTicketTable.Object; }

    // VFX DataTable
    static ConstructorHelpers::FObjectFinder<UDataTable> VFXT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/VFX/DT_VFX.DT_VFX'")
    );
    if (VFXT.Succeeded())
    {
        VFXDataTable = VFXT.Object;
    }

    // TierUnlock DataTable — 티어별 강화 해금 (구 DT_BuildingLevel 의 UnlockedEnhancements 승계)
    static ConstructorHelpers::FObjectFinder<UDataTable> TUT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Building/DT_TierUnlock.DT_TierUnlock'")
    );
    if (TUT.Succeeded())
    {
        TierUnlockDataTable = TUT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> CIT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/WorldMap/DT_CountryInfo.DT_CountryInfo'")
    );
    if (CIT.Succeeded())
    {
        CountryInfoDataTable = CIT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> CDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/WorldMap/DT_CountryDemand.DT_CountryDemand'")
    );
    if (CDT.Succeeded())
    {
        CountryDemandDataTable = CDT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> CMRT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/WorldMap/DT_CountryMarketRole.DT_CountryMarketRole'")
    );
    if (CMRT.Succeeded())
    {
        CountryMarketRoleDataTable = CMRT.Object;
    }

    // Company Info (산업 메타: Icon, DisplayName, AccentColor)
    static ConstructorHelpers::FObjectFinder<UDataTable> CIDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/DT_CompanyInfo.DT_CompanyInfo'")
    );
    if (CIDT.Succeeded())
    {
        CompanyInfoDataTable = CIDT.Object;
    }

    // Mission (미션 체인 정의 — RowName = MissionID)
    static ConstructorHelpers::FObjectFinder<UDataTable> MSDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Mission/DT_Mission.DT_Mission'")
    );
    if (MSDT.Succeeded())
    {
        MissionDataTable = MSDT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> GT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Mission/DT_Goal.DT_Goal'"));
    if (GT.Succeeded()) { GoalDataTable = GT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> QT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/LiveOps/DT_Quest.DT_Quest'"));
    if (QT.Succeeded()) { QuestDataTable = QT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> ATT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/LiveOps/DT_Attendance.DT_Attendance'"));
    if (ATT.Succeeded()) { AttendanceDataTable = ATT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> BTC(
        TEXT("DataTable'/Game/CompanyGrowth/Table/SideContent/DT_BusinessTripCard.DT_BusinessTripCard'"));
    if (BTC.Succeeded()) { BusinessTripCardDataTable = BTC.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> CFU(
        TEXT("DataTable'/Game/CompanyGrowth/Table/SideContent/DT_CompanyFeatureUnlock.DT_CompanyFeatureUnlock'"));
    if (CFU.Succeeded()) { CompanyFeatureUnlockDataTable = CFU.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> SDL(
        TEXT("DataTable'/Game/CompanyGrowth/Table/SideContent/DT_SideDungeonLoot.DT_SideDungeonLoot'"));
    if (SDL.Succeeded()) { SideDungeonLootDataTable = SDL.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> TCT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/SideContent/DT_TrainingCourse.DT_TrainingCourse'"));
    if (TCT.Succeeded()) { TrainingCourseDataTable = TCT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> TTT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/SideContent/DT_TrainingTopic.DT_TrainingTopic'"));
    if (TTT.Succeeded()) { TrainingTopicDataTable = TTT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> SKF(
        TEXT("DataTable'/Game/CompanyGrowth/Table/SideContent/DT_SkylineFloor.DT_SkylineFloor'"));
    if (SKF.Succeeded()) { SkylineFloorDataTable = SKF.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> SKT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/SideContent/DT_SkylineTower.DT_SkylineTower'"));
    if (SKT.Succeeded()) { SkylineTowerDataTable = SKT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> SKN(
        TEXT("DataTable'/Game/CompanyGrowth/Table/SideContent/DT_SkylineTenant.DT_SkylineTenant'"));
    if (SKN.Succeeded()) { SkylineTenantDataTable = SKN.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> LOET(
        TEXT("DataTable'/Game/CompanyGrowth/Table/LiveOps/DT_LiveOpsEvent.DT_LiveOpsEvent'"));
    if (LOET.Succeeded()) { LiveOpsEventDataTable = LOET.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> LONT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/LiveOps/DT_LiveOpsNotice.DT_LiveOpsNotice'"));
    if (LONT.Succeeded()) { LiveOpsNoticeDataTable = LONT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> LOMT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/LiveOps/DT_LiveOpsMail.DT_LiveOpsMail'"));
    if (LOMT.Succeeded()) { LiveOpsMailDataTable = LOMT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> PNIT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/UI/DT_PanelIntro.DT_PanelIntro'"));
    if (PNIT.Succeeded()) { PanelIntroDataTable = PNIT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> HLPT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/UI/DT_Help.DT_Help'"));
    if (HLPT.Succeeded()) { HelpDataTable = HLPT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> CETT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Cloud/DT_CloudErrorText.DT_CloudErrorText'"));
    if (CETT.Succeeded()) { CloudErrorTextDataTable = CETT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> LTPT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/UI/DT_LoadingTip.DT_LoadingTip'"));
    if (LTPT.Succeeded()) { LoadingTipDataTable = LTPT.Object; }

    // Recipe DataTables (제조업 타입별)
    static ConstructorHelpers::FObjectFinder<UDataTable> RHT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/Recipe/DT_Recipe_Electronics.DT_Recipe_Electronics'")
    );
    if (RHT.Succeeded()) { RecipeDataTable_Electronics = RHT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> RAT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/Recipe/DT_Recipe_Automobile.DT_Recipe_Automobile'")
    );
    if (RAT.Succeeded()) { RecipeDataTable_Automobile = RAT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> RST(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/Recipe/DT_Recipe_Semiconductor.DT_Recipe_Semiconductor'")
    );
    if (RST.Succeeded()) { RecipeDataTable_Semiconductor = RST.Object; }

    // HQ Level DataTable
    static ConstructorHelpers::FObjectFinder<UDataTable> HQLT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/DT_HQLevel.DT_HQLevel'")
    );
    if (HQLT.Succeeded())
    {
        HQLevelDataTable = HQLT.Object;
    }

    // City Plot DataTable (도시 블록 부지)
    static ConstructorHelpers::FObjectFinder<UDataTable> CPLT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/City/DT_CityPlot.DT_CityPlot'")
    );
    if (CPLT.Succeeded())
    {
        CityPlotDataTable = CPLT.Object;
    }

    if (FPackageName::DoesPackageExist(TEXT("/Game/CompanyGrowth/Table/City/DT_CityMapPlot")))
    {
        static ConstructorHelpers::FObjectFinder<UDataTable> CMPT(
            TEXT("DataTable'/Game/CompanyGrowth/Table/City/DT_CityMapPlot.DT_CityMapPlot'"));
        if (CMPT.Succeeded()) CityMapPlotDataTable = CMPT.Object;
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] DT_CityMapPlot package is missing"));
    }

    if (FPackageName::DoesPackageExist(TEXT("/Game/CompanyGrowth/Data/City/DA_CityMapConfig")))
    {
        static ConstructorHelpers::FObjectFinder<UCityMapConfig> CMCF(
            TEXT("/Game/CompanyGrowth/Data/City/DA_CityMapConfig.DA_CityMapConfig"));
        if (CMCF.Succeeded()) CityMapConfig = CMCF.Object;
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] DA_CityMapConfig package is missing"));
    }

    // City Dressing DataTable (도시 거리·빈 부지 패치 슬롯)
    static ConstructorHelpers::FObjectFinder<UDataTable> CDRT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/City/DT_CityDressing.DT_CityDressing'")
    );
    if (CDRT.Succeeded())
    {
        CityDressingDataTable = CDRT.Object;
    }

    // City Company DataTable (도시 인수 — 스카이라인 가상회사)
    static ConstructorHelpers::FObjectFinder<UDataTable> CCMP(
        TEXT("DataTable'/Game/CompanyGrowth/Table/CityCompany/DT_CityCompany.DT_CityCompany'")
    );
    if (CCMP.Succeeded())
    {
        CityCompanyDataTable = CCMP.Object;
    }

    // Menu Unlock DataTable
    static ConstructorHelpers::FObjectFinder<UDataTable> MULT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Menu/DT_MenuUnlock.DT_MenuUnlock'")
    );
    if (MULT.Succeeded())
    {
        MenuUnlockDataTable = MULT.Object;
    }

    // Profile Image DataTable
    static ConstructorHelpers::FObjectFinder<UDataTable> PIDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/UI/DT_ProfileImage.DT_ProfileImage'")
    );
    if (PIDT.Succeeded())
    {
        ProfileImageDataTable = PIDT.Object;
    }

    // Department Display Name DataTable (산업 × 부서 → 표시명)
    static ConstructorHelpers::FObjectFinder<UDataTable> DDPT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_DepartmentDisplay.DT_DepartmentDisplay'")
    );
    if (DDPT.Succeeded())
    {
        DepartmentDisplayDataTable = DDPT.Object;
    }

    // Quality Grade Display DataTable (산업 × 품질등급 → 한국어 라벨)
    static ConstructorHelpers::FObjectFinder<UDataTable> QGDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/DT_QualityGradeDisplay.DT_QualityGradeDisplay'")
    );
    if (QGDT.Succeeded())
    {
        QualityGradeDisplayDataTable = QGDT.Object;
    }

    // Employee Potential Option Display DataTable
    static ConstructorHelpers::FObjectFinder<UDataTable> EPDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_EmployeePotentialDisplay.DT_EmployeePotentialDisplay'")
    );
    if (EPDT.Succeeded())
    {
        PotentialOptionDisplayDataTable = EPDT.Object;
    }

    // Employee Additional Option Display DataTable
    static ConstructorHelpers::FObjectFinder<UDataTable> EADT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Employee/DT_EmployeeAdditionalDisplay.DT_EmployeeAdditionalDisplay'")
    );
    if (EADT.Succeeded())
    {
        AdditionalOptionDisplayDataTable = EADT.Object;
    }

    // Trade Order Tier Display DataTable
    static ConstructorHelpers::FObjectFinder<UDataTable> TOTT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/WorldMap/DT_TradeOrderTierDisplay.DT_TradeOrderTierDisplay'")
    );
    if (TOTT.Succeeded())
    {
        TradeOrderTierDisplayDataTable = TOTT.Object;
    }

    // Step Display Name DataTable (산업 × variant × step → 표시명)
    static ConstructorHelpers::FObjectFinder<UDataTable> SDNT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/DT_StepDisplayName.DT_StepDisplayName'")
    );
    if (SDNT.Succeeded())
    {
        StepDisplayNameDataTable = SDNT.Object;
    }

    // Discipline Display DataTable (산업 → 6직능 슬롯 표시명)
    static ConstructorHelpers::FObjectFinder<UDataTable> DDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Company/DT_DisciplineDisplay.DT_DisciplineDisplay'")
    );
    if (DDT.Succeeded())
    {
        DisciplineDisplayDataTable = DDT.Object;
    }

    // Building Enhancement Definition DataTable (슬롯 메타데이터 — 아이콘/이름/설명/카테고리/SortOrder)
    static ConstructorHelpers::FObjectFinder<UDataTable> BEDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Building/DT_BuildingEnhancementDefinition.DT_BuildingEnhancementDefinition'")
    );
    if (BEDT.Succeeded())
    {
        BuildingEnhancementDefinitionDataTable = BEDT.Object;
    }

    // World Factory Upgrade Definition DataTable (세계지도 국가 공장 강화 5종 — 메타데이터/밸런스)
    static ConstructorHelpers::FObjectFinder<UDataTable> WFUDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/WorldMap/DT_WorldFactoryUpgradeDefinition.DT_WorldFactoryUpgradeDefinition'")
    );
    if (WFUDT.Succeeded())
    {
        WorldFactoryUpgradeDefinitionDataTable = WFUDT.Object;
    }

    // Mine Upgrade Definition DataTable (세계지도 채광 강화 2종 — 메타데이터/밸런스)
    static ConstructorHelpers::FObjectFinder<UDataTable> MUDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/WorldMap/DT_MineUpgradeDefinition.DT_MineUpgradeDefinition'")
    );
    if (MUDT.Succeeded())
    {
        MineUpgradeDefinitionDataTable = MUDT.Object;
    }

    // Factory Upgrade Definition DataTable (BrickFactory 강화 5종 — 메타데이터/밸런스)
    static ConstructorHelpers::FObjectFinder<UDataTable> FUDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Factory/DT_FactoryUpgradeDefinition.DT_FactoryUpgradeDefinition'")
    );
    if (FUDT.Succeeded())
    {
        FactoryUpgradeDefinitionDataTable = FUDT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> FactoryAppearanceFinder(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Factory/DT_FactoryAppearance.DT_FactoryAppearance'"));
    if (FactoryAppearanceFinder.Succeeded())
    {
        FactoryAppearanceDataTable = FactoryAppearanceFinder.Object;
    }

    // Building Trait DataTable (BUILDING_TRAIT_SYSTEM v1.1 — 105행)
    static ConstructorHelpers::FObjectFinder<UDataTable> BTDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Building/DT_BuildingTrait.DT_BuildingTrait'")
    );
    if (BTDT.Succeeded())
    {
        BuildingTraitDataTable = BTDT.Object;
    }

    // Building Trait Set Bonus DataTable (38행 = 19분야 x 2/3세트)
    static ConstructorHelpers::FObjectFinder<UDataTable> BTSBDT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Building/DT_BuildingTraitSetBonus.DT_BuildingTraitSetBonus'")
    );
    if (BTSBDT.Succeeded())
    {
        BuildingTraitSetBonusDataTable = BTSBDT.Object;
    }

    static ConstructorHelpers::FObjectFinder<UDataTable> OSPT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Office/DT_OfficeStarterPreset.DT_OfficeStarterPreset'")
    );
    if (OSPT.Succeeded()) { OfficeStarterPresetDataTable = OSPT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> IMPT(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Office/DT_IndustryMoodPalette.DT_IndustryMoodPalette'")
    );
    if (IMPT.Succeeded()) { IndustryMoodPaletteDataTable = IMPT.Object; }

    static ConstructorHelpers::FObjectFinder<UDataTable> GachaBoxVisualFinder(
        TEXT("DataTable'/Game/CompanyGrowth/Table/UI/DT_GachaBoxVisual.DT_GachaBoxVisual'"));
    if (GachaBoxVisualFinder.Succeeded()) { GachaBoxVisualDataTable = GachaBoxVisualFinder.Object; }
    static ConstructorHelpers::FObjectFinder<UDataTable> GachaIconBoundsFinder(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Gacha/DT_GachaIconBounds.DT_GachaIconBounds'"));
    if (GachaIconBoundsFinder.Succeeded()) { GachaIconBoundsDataTable = GachaIconBoundsFinder.Object; }
    static ConstructorHelpers::FObjectFinder<UDataTable> GachaRarityOddsFinder(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Gacha/DT_GachaRarityOdds.DT_GachaRarityOdds'"));
    if (GachaRarityOddsFinder.Succeeded()) { GachaRarityOddsDataTable = GachaRarityOddsFinder.Object; }
    static ConstructorHelpers::FObjectFinder<UDataTable> GachaPityRuleFinder(
        TEXT("DataTable'/Game/CompanyGrowth/Table/Gacha/DT_GachaPityRule.DT_GachaPityRule'"));
    if (GachaPityRuleFinder.Succeeded()) { GachaPityRuleDataTable = GachaPityRuleFinder.Object; }

}

void UTableManagerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);

    InitializeWidgetTable();
    InitializeBuildableTable();
    InitializeInteractableTable();
    InitializeBuildingTable();
    InitializeWorkerCosmeticTable();
    InitializeFunnyTables();
    InitializeResourceTable();
    InitializeBuildingSkinTable();
    InitializeBuildingLightTable();
    InitializeDecorationCardTable();
    InitializeDecorationCatalog();
    InitializeDecorationDataTable();
    InitializeWorkstationCardTable();
    InitializeWorkstationSetupLevelTable();
    InitializeWorkstationUpgradeTable();
    InitializeUIIconTable();
    InitializeGameProjectTable();
    InitializeProjectGenreTable();
    InitializeTierRankTitleTable();
    InitializeIndustryProfileTable();
    InitializeCriticDisplayTable();
    InitializeReviewCommentTable();
    InitializeTradeOrderBalanceTable();
    InitializeMarketBalanceTable();
    InitializeInstantFinishBalanceTable();
    InitializeAccelerationTicketTable();
    InitializeVFXTable();
    InitializeTierUnlockTable();
    InitializeCountryInfoTable();
    InitializeMissionTable();
    InitializeGoalTable();
    InitializeQuestTables();
    InitializeAttendanceTable();
    InitializeSideContentTables();
    InitializeLiveOpsTables();
    InitializePanelIntroTable();
    InitializeHelpTable();
    InitializeCloudErrorTextTable();
    InitializeLoadingTipTable();
    InitializeCountryDemandTable();
    InitializeCountryMarketRoleTable();
    InitializeCompanyInfoTable();
    InitializeDepartmentDisplayTable();
    InitializeQualityGradeDisplayTable();
    InitializeEmployeePotentialDisplayTables();
    InitializeTradeOrderTierDisplayTable();
    InitializeStepDisplayNameTable();
    InitializeDisciplineDisplayTable();
    InitializeUIVFXTexTable();
    InitializePanelThemeTable();
    InitializeLaunchLootBandTable();
    InitializeShopItemTable();
    InitializeEmployeeEquipmentTables();
    InitializeLaunchLootTable();
    InitializeBuildingEnhancementDefinitionTable();
    InitializeWorldFactoryUpgradeDefinitionTable();
    InitializeMineUpgradeDefinitionTable();
    InitializeFactoryUpgradeDefinitionTable();
    InitializeFactoryAppearanceTable();
    InitializeBuildingTraitTable();
    InitializeBuildingTraitSetBonusTable();
    InitializeOfficeStarterPresetTable();
    InitializeEventChoiceIconTable();
    InitializeIndustryMoodPaletteTable();
    InitializeRecipeTable_Electronics();
    InitializeRecipeTable_Automobile();
    InitializeRecipeTable_Semiconductor();
    InitializeHQLevelTable();
    InitializeMenuUnlockTable();
    InitializeProfileImageTable();
    InitializeCityPlotTable();
    InitializeCityMapTables();
    InitializeCityDressingTable();
    InitializeCityCompanyTable();
    InitializeGachaBoxVisualTable();
    InitializeGachaIconBoundsTable();
    InitializeGachaOddsTables();

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] Widget Table Initialized (%d entries)"), WidgetTable.Num());
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] BuildTable Table Initialized (%d entries)"), BuildTable.Num());
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] InteractableTable Table Initialized (%d entries)"), InteractableTable.Num());
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] BuildingTable Table Initialized (%d entries)"), BuildingTable.Num());
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] ResourceTable Initialized (%d entries)"), ResourceTable.Num());
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] BuildingSkinTable Initialized (%d entries)"), BuildingSkinTable.Num());
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] BuildingLightTable Initialized (%d entries)"), BuildingLightTable.Num());
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] DecorationCardTable Initialized (%d entries)"), DecorationCardTable.Num());
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] DecorationDataTable Initialized (%d entries)"), DecorationDataTable.Num());
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] WorkstationCardTable Initialized (%d entries)"), WorkstationCardTable.Num());
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] HQLevelTable Initialized (%d entries)"), HQLevelTable.Num());
}

void UTableManagerSubsystem::Deinitialize()
{
    Super::Deinitialize();
}


void UTableManagerSubsystem::InitializeWidgetTable()
{
    if (!WidgetDataTable)
    {
        UE_LOG(LogTemp, Error, TEXT("InitializeWidgetTable: WidgetDataTable is not set! Please assign it in the editor."));
        return;
    }

    TArray<FWidgetDataTable*> Rows; 
    WidgetDataTable->GetAllRows<FWidgetDataTable>(TEXT("InitializeWidgetTable"), Rows);

    for (FWidgetDataTable* Row : Rows)
    {
        if (Row)
        {
            WidgetTable.Add(Row->WidgetType, Row->WidgetClass); // Row->WidgetType 사용
        }
    }
    UE_LOG(LogTemp, Log, TEXT("InitializeWidgetTable: Loaded %d widget entries."), WidgetTable.Num());
}

void UTableManagerSubsystem::InitializeBuildableTable()
{
    if (!BuildableDataTable)
    {
        UE_LOG(LogTemp, Error, TEXT("InitializeBuildableTable: BuildableDataTable is not set! Please assign it in the editor."));
        return;
    }
    if (!TableManagerRowStructMatches<FBuildableCardTable>(BuildableDataTable, TEXT("BuildableDataTable")))
    {
        return;
    }

    // DataTable의 RowMap을 순회하면서 Row Name을 키로 사용
    const TMap<FName, uint8*>& RowMap = BuildableDataTable->GetRowMap();

    for (const auto& Pair : RowMap)
    {
        FName RowName = Pair.Key;
        FBuildableCardTable* Row = reinterpret_cast<FBuildableCardTable*>(Pair.Value);

        if (Row)
        {
            Row->RowName = RowName;  // RowName을 구조체에 저장
            BuildTable.Add(RowName, *Row);  // RowName을 키로 사용
        }
    }
    UE_LOG(LogTemp, Log, TEXT("InitializeBuildableTable: Loaded %d buildable entries."), BuildTable.Num());
}

void UTableManagerSubsystem::InitializeInteractableTable()
{
    if (!InteractableDataTable)
    {
        UE_LOG(LogTemp, Error, TEXT("InitializeInteractableTable: InteractableDataTable is not set! Please assign it in the editor."));
        return;
    }
    if (!TableManagerRowStructMatches<FInteractableInfo>(InteractableDataTable, TEXT("InteractableDataTable")))
    {
        return;
    }

    // DataTable의 RowMap을 순회하면서 Row Name을 키로 사용
    const TMap<FName, uint8*>& RowMap = InteractableDataTable->GetRowMap();

    for (const auto& Pair : RowMap)
    {
        FName RowName = Pair.Key;
        FInteractableInfo* Row = reinterpret_cast<FInteractableInfo*>(Pair.Value);

        if (Row)
        {
            Row->RowName = RowName;  // RowName을 구조체에 저장
            InteractableTable.Add(RowName, *Row);  // RowName을 키로 사용
        }
    }

    UE_LOG(LogTemp, Log, TEXT("InitializeInteractableMap: Loaded %d  interactable entries."), InteractableTable.Num());
}

void UTableManagerSubsystem::InitializeBuildingTable()
{
    if (!BuildingDataTable)
    {
        UE_LOG(LogTemp, Error, TEXT("InitializeBuildingTable: BuildingDataTable is not set! Please assign it in the editor."));
        return;
    }
    if (!TableManagerRowStructMatches<FBuildingData>(BuildingDataTable, TEXT("BuildingDataTable")))
    {
        return;
    }

    // DataTable의 RowMap을 순회하면서 Row Name을 키로 사용
    const TMap<FName, uint8*>& RowMap = BuildingDataTable->GetRowMap();

    for (const auto& Pair : RowMap)
    {
        FName RowName = Pair.Key;
        FBuildingData* Row = reinterpret_cast<FBuildingData*>(Pair.Value);

        if (Row)
        {
            BuildingTable.Add(RowName, *Row);  // Row Name을 키로 사용
        }
    }

    UE_LOG(LogTemp, Log, TEXT("InitializeBuildingTable: Loaded %d building entries."), BuildingTable.Num());
}

TSubclassOf<UUserWidget> UTableManagerSubsystem::GetWidgetClass(EWidgetType Type) const
{
    if (const TSubclassOf<UUserWidget>* Found = WidgetTable.Find(Type))
    {
        return *Found;
    }
    return nullptr;
}

TArray<FBuildableCardTable> UTableManagerSubsystem::GetBuildableInfos() const
{
    TArray<FBuildableCardTable> BuildableInfos;
    BuildableInfos.Reserve(BuildTable.Num());

    for (const auto& Pair : BuildTable)
    {
        BuildableInfos.Add(Pair.Value);
    }

    return BuildableInfos;
}

bool UTableManagerSubsystem::GetBuildableInfo(FName RowName, FBuildableCardTable& OutInfo) const
{
    if (const FBuildableCardTable* Found = BuildTable.Find(RowName))
    {
        OutInfo = *Found;
        return true;
    }
    return false;
}

FInteractableInfo UTableManagerSubsystem::GetInteractableInfo(FName RowName, bool& bOutSuccess) const
{
    bOutSuccess = false;
    if (InteractableTable.Contains(RowName))
    {
        bOutSuccess = true;
        return InteractableTable[RowName];
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManager] Row '%s' not found in InteractableTable!"), *RowName.ToString());
    return FInteractableInfo();
}

FBuildingData UTableManagerSubsystem::GetBuildingData(FName RowName, bool& bOutSuccess) const
{
    bOutSuccess = false;
    if (BuildingTable.Contains(RowName)) // TMap에서 조회
    {
        bOutSuccess = true;
        return BuildingTable[RowName];
    }

    UE_LOG(LogTemp, Warning, TEXT("GetBuildingData: Row '%s' not found in BuildingTable!"), *RowName.ToString());
    return FBuildingData();
}

void UTableManagerSubsystem::InitializeWorkerCosmeticTable()
{
    if (!WorkerCosmeticDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] WorkerCosmeticDataTable is NULL"));
        return;
    }

    WorkerCosmeticTableMap.Empty();

    const TArray<FName> RowNames = WorkerCosmeticDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        if (const FWorkerCosmeticTable* Row = WorkerCosmeticDataTable->FindRow<FWorkerCosmeticTable>(RowName, TEXT("InitializeWorkerCosmeticTable")))
        {
            WorkerCosmeticTableMap.Add(RowName, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] WorkerCosmeticTable Initialized (%d entries)"), WorkerCosmeticTableMap.Num());
}

FWorkerCosmeticTable UTableManagerSubsystem::GetWorkerCosmeticData(FName RowName, bool& bOutSuccess) const
{
    if (const FWorkerCosmeticTable* Found = WorkerCosmeticTableMap.Find(RowName))
    {
        bOutSuccess = true;
        return *Found;
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] GetWorkerCosmeticData '%s' not found"), *RowName.ToString());
    bOutSuccess = false;
    return FWorkerCosmeticTable();
}

void UTableManagerSubsystem::InitializeFunnyTables()
{
    FunnyWorkerCosmeticTableMap.Empty();
    if (FunnyWorkerCosmeticDataTable)
    {
        for (const FName& RowName : FunnyWorkerCosmeticDataTable->GetRowNames())
        {
            if (const FFunnyWorkerCosmeticTable* Row =
                FunnyWorkerCosmeticDataTable->FindRow<FFunnyWorkerCosmeticTable>(RowName, TEXT("InitializeFunnyTables")))
            {
                FunnyWorkerCosmeticTableMap.Add(RowName, *Row);
            }
        }
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] FunnyWorkerCosmeticDataTable is NULL"));
    }

    FunnyPartPoolRows.Empty();
    FunnyPartRowsById.Empty();
    if (FunnyPartPoolDataTable)
    {
        // 결정성이 여기서 전이된다 — 픽커가 이 배열의 인덱스를 뽑으므로 GetRowNames() 의 TMap 순회 순서를
        // 그대로 쓰면 실행마다 직원 외형이 뒤섞이고 픽커 테스트는 그 회귀를 잡지 못한다.
        TArray<FName> RowNames = FunnyPartPoolDataTable->GetRowNames();
        RowNames.Sort(FNameLexicalLess());
        for (const FName& RowName : RowNames)
        {
            if (const FFunnyPartPoolTable* Row =
                FunnyPartPoolDataTable->FindRow<FFunnyPartPoolTable>(RowName, TEXT("InitializeFunnyTables")))
            {
                FunnyPartPoolRows.Add(*Row);
                FunnyPartRowsById.Add(RowName, *Row);
            }
        }
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] FunnyPartPoolDataTable is NULL"));
    }

    FunnyWardrobeRows.Empty();
    FunnyWardrobeRows.SetNum(static_cast<int32>(EFunnyWardrobeCategory::Max));
    if (FunnyWardrobeDataTable)
    {
        // 파츠풀과 같은 이유로 정렬한다 — GetRowNames() 순서를 그대로 쓰면 실행마다 직원 옷이 뒤바뀐다.
        TArray<FName> WardrobeNames = FunnyWardrobeDataTable->GetRowNames();
        WardrobeNames.Sort(FNameLexicalLess());
        for (const FName& RowName : WardrobeNames)
        {
            const FFunnyWardrobeTable* Row =
                FunnyWardrobeDataTable->FindRow<FFunnyWardrobeTable>(RowName, TEXT("InitializeFunnyTables"));
            if (!Row || Row->Weight <= 0) { continue; }
            const int32 Index = static_cast<int32>(Row->Category);
            if (FunnyWardrobeRows.IsValidIndex(Index))
            {
                FunnyWardrobeRows[Index].Emplace(Row->Color, Row->Weight);
            }
        }
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] FunnyWardrobeDataTable is NULL"));
    }

    FunnyGarmentStyles.Empty();
    if (FunnyGarmentStyleDataTable)
    {
        for (const FName& RowName : FunnyGarmentStyleDataTable->GetRowNames())
        {
            if (const FFunnyGarmentStyleTable* Row =
                FunnyGarmentStyleDataTable->FindRow<FFunnyGarmentStyleTable>(RowName, TEXT("InitializeFunnyTables")))
            {
                FunnyGarmentStyles.Add(RowName, *Row);
            }
        }
    }

    FunnyExpressionMap.Empty();
    BuildFunnyFaceStyles(FunnyFaceStyleDataTable, FunnyFaceStyles);
    if (FunnyExpressionDataTable)
    {
        for (const FName& RowName : FunnyExpressionDataTable->GetRowNames())
        {
            if (const FFunnyExpressionTable* Row =
                FunnyExpressionDataTable->FindRow<FFunnyExpressionTable>(RowName, TEXT("InitializeFunnyTables")))
            {
                FunnyExpressionMap.Add(Row->Expression, *Row);
            }
        }
        if (FunnyExpressionMap.Num() != static_cast<int32>(EWorkerFaceExpression::Max))
        {
            UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] DT_FunnyExpression 행 %d/%d — CSV 재임포트 필요"),
                FunnyExpressionMap.Num(), static_cast<int32>(EWorkerFaceExpression::Max));
        }
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] FunnyExpressionDataTable is NULL"));
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] FunnyTables Initialized (cosmetic=%d pool=%d expr=%d)"),
        FunnyWorkerCosmeticTableMap.Num(), FunnyPartPoolRows.Num(), FunnyExpressionMap.Num());
}

bool UTableManagerSubsystem::BuildFunnyFaceStyles(const UDataTable* DataTable, TArray<FFunnyFaceStyleTable>& OutStyles)
{
    OutStyles.Empty();
    if (!DataTable || DataTable->GetRowStruct() != FFunnyFaceStyleTable::StaticStruct())
    {
        UE_LOG(LogTemp, Warning, TEXT("[FaceStyle] DT_FunnyFaceStyle missing or has wrong row struct"));
        return false;
    }

    TArray<FName> RowNames = DataTable->GetRowNames();
    if (RowNames.IsEmpty())
    {
        UE_LOG(LogTemp, Warning, TEXT("[FaceStyle] DT_FunnyFaceStyle has no rows"));
        return false;
    }
    TArray<FFunnyFaceStyleTable> Sorted;
    Sorted.Reserve(RowNames.Num());
    for (const FName RowName : RowNames)
    {
        const FFunnyFaceStyleTable* Row = DataTable->FindRow<FFunnyFaceStyleTable>(RowName, TEXT("BuildFunnyFaceStyles"));
        if (!Row || Row->StyleIndex < 0 || Row->EyesAtlas.IsNull() || Row->MouthAtlas.IsNull())
        {
            UE_LOG(LogTemp, Warning, TEXT("[FaceStyle] Invalid row %s (index or atlas path)"), *RowName.ToString());
            return false;
        }
        Sorted.Add(*Row);
    }
    Sorted.Sort([](const FFunnyFaceStyleTable& A, const FFunnyFaceStyleTable& B)
    {
        return A.StyleIndex < B.StyleIndex;
    });
    for (int32 Index = 0; Index < Sorted.Num(); ++Index)
    {
        if (Sorted[Index].StyleIndex != Index)
        {
            UE_LOG(LogTemp, Warning, TEXT("[FaceStyle] StyleIndex must be unique and contiguous from zero (expected %d, got %d)"),
                Index, Sorted[Index].StyleIndex);
            return false;
        }
    }
    OutStyles = MoveTemp(Sorted);
    return true;
}

FFunnyWorkerCosmeticTable UTableManagerSubsystem::GetFunnyWorkerCosmeticData(FName RowName, bool& bOutSuccess) const
{
    if (const FFunnyWorkerCosmeticTable* Found = FunnyWorkerCosmeticTableMap.Find(RowName))
    {
        bOutSuccess = true;
        return *Found;
    }
    bOutSuccess = false;
    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] GetFunnyWorkerCosmeticData '%s' not found"), *RowName.ToString());
    return FFunnyWorkerCosmeticTable();
}

FLinearColor UTableManagerSubsystem::PickWardrobeColor(EFunnyWardrobeCategory Category, int32 EmployeeID) const
{
    // 축마다 솔트를 달리해야 상의/하의/포인트가 서로 상관되지 않는다.
    static const uint32 Salts[] = { 0x1B873593u, 0xCC9E2D51u, 0x85EBCA77u };
    const int32 Index = static_cast<int32>(Category);
    if (!FunnyWardrobeRows.IsValidIndex(Index) || FunnyWardrobeRows[Index].Num() == 0)
    {
        return FLinearColor::Gray;
    }
    const TArray<TPair<FLinearColor, int32>>& Rows = FunnyWardrobeRows[Index];
    int32 Total = 0;
    for (const TPair<FLinearColor, int32>& Row : Rows) { Total += Row.Value; }
    if (Total <= 0) { return FLinearColor::Gray; }

    const uint32 Salt = Salts[Index % UE_ARRAY_COUNT(Salts)];
    int32 Roll = static_cast<int32>(FFunnyPartPicker::Hash(EmployeeID, Salt) % static_cast<uint32>(Total));
    for (const TPair<FLinearColor, int32>& Row : Rows)
    {
        Roll -= Row.Value;
        if (Roll < 0) { return Row.Key; }
    }
    return Rows.Last().Key;
}

TArray<FFunnyPartPoolTable> UTableManagerSubsystem::GetFunnyPartPool(EFunnyPartSlot PartSlot, EEmployeeGender Gender) const
{
    TArray<FFunnyPartPoolTable> Out;
    for (const FFunnyPartPoolTable& Row : FunnyPartPoolRows)
    {
        if (Row.PartSlot == PartSlot && Row.Weight > 0
            && FFunnyPartPicker::IsGenderMatch(Row.Gender, Gender))
        {
            Out.Add(Row);
        }
    }
    return Out;
}

const FFunnyExpressionTable* UTableManagerSubsystem::GetFunnyExpressionFace(EWorkerFaceExpression Expression) const
{
    if (const FFunnyExpressionTable* Found = FunnyExpressionMap.Find(Expression))
    {
        return Found;
    }
    bool bAlreadyWarned = false;
    WarnedMissingFaceExpressions.Add(Expression, &bAlreadyWarned);
    if (!bAlreadyWarned)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] DT_FunnyExpression 에 %s 행 없음 — 얼굴 칸 미적용"),
            *UEnum::GetValueAsString(Expression));
    }
    return nullptr;
}

void UTableManagerSubsystem::InitializeResourceTable()
{
    if (!ResourceDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("InitializeResourceTable: ResourceDataTable is nullptr!"));
        return;
    }

    ResourceTable.Empty();

    TArray<FName> RowNames = ResourceDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FResourceInfo* Row = ResourceDataTable->FindRow<FResourceInfo>(RowName, TEXT("InitializeResourceTable"));
        if (Row)
        {
            ResourceTable.Add(Row->ResourceType, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] Resource Table Initialized (%d entries)"), ResourceTable.Num());
}

FResourceInfo UTableManagerSubsystem::GetResourceInfo(EResourceType ResourceType, bool& bOutSuccess) const
{
    if (const FResourceInfo* Found = ResourceTable.Find(ResourceType))
    {
        bOutSuccess = true;
        return *Found;
    }

    UE_LOG(LogTemp, Warning, TEXT("GetResourceInfo: ResourceType '%d' not found!"), (int32)ResourceType);
    bOutSuccess = false;
    return FResourceInfo();
}

void UTableManagerSubsystem::InitializeBuildingSkinTable()
{
    if (!BuildingSkinDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("InitializeBuildingSkinTable: BuildingSkinDataTable is nullptr!"));
        return;
    }

    BuildingSkinTable.Empty();

    TArray<FName> RowNames = BuildingSkinDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FBuildingSkinData* Row = BuildingSkinDataTable->FindRow<FBuildingSkinData>(RowName, TEXT("InitializeBuildingSkinTable"));
        if (Row)
        {
            BuildingSkinTable.Add(Row->SkinID, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] BuildingSkin Table Initialized (%d entries)"), BuildingSkinTable.Num());
}

FBuildingSkinData UTableManagerSubsystem::GetBuildingSkinData(int32 SkinID, bool& bOutSuccess) const
{
    if (const FBuildingSkinData* Found = BuildingSkinTable.Find(SkinID))
    {
        bOutSuccess = true;
        return *Found;
    }

    UE_LOG(LogTemp, Warning, TEXT("GetBuildingSkinData: SkinID '%d' not found!"), SkinID);
    bOutSuccess = false;
    return FBuildingSkinData();
}

TArray<FBuildingSkinData> UTableManagerSubsystem::GetBuildingSkinsByRarity(ELootBoxRarity Rarity) const
{
    TArray<FBuildingSkinData> Result;

    for (const auto& Pair : BuildingSkinTable)
    {
        if (Pair.Value.Rarity == Rarity)
        {
            Result.Add(Pair.Value);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] GetBuildingSkinsByRarity(%d): Found %d skins"),
        (int32)Rarity, Result.Num());

    return Result;
}

void UTableManagerSubsystem::InitializeBuildingLightTable()
{
    if (!BuildingLightDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("InitializeBuildingLightTable: BuildingLightDataTable is nullptr!"));
        return;
    }

    BuildingLightTable.Empty();

    TArray<FName> RowNames = BuildingLightDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FBuildingLightData* Row = BuildingLightDataTable->FindRow<FBuildingLightData>(RowName, TEXT("InitializeBuildingLightTable"));
        if (Row)
        {
            BuildingLightTable.Add(Row->LightID, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] BuildingLight Table Initialized (%d entries)"), BuildingLightTable.Num());
}

FBuildingLightData UTableManagerSubsystem::GetBuildingLightData(int32 LightID, bool& bOutSuccess) const
{
    if (const FBuildingLightData* Found = BuildingLightTable.Find(LightID))
    {
        bOutSuccess = true;
        return *Found;
    }

    UE_LOG(LogTemp, Warning, TEXT("GetBuildingLightData: LightID '%d' not found!"), LightID);
    bOutSuccess = false;
    return FBuildingLightData();
}

TArray<FBuildingLightData> UTableManagerSubsystem::GetBuildingLightsByRarity(ELootBoxRarity Rarity) const
{
    TArray<FBuildingLightData> Result;
    for (const auto& Pair : BuildingLightTable)
    {
        if (Pair.Value.Rarity == Rarity)
        {
            Result.Add(Pair.Value);
        }
    }
    return Result;
}

TArray<FBuildingLightData> UTableManagerSubsystem::GetAllBuildingLights() const
{
    TArray<FBuildingLightData> Result;
    Result.Reserve(BuildingLightTable.Num());
    for (const auto& Pair : BuildingLightTable)
    {
        Result.Add(Pair.Value);
    }
    // 카드 진열은 LightID 오름차순으로 (희귀도 낮은 → 높은 순서 보장)
    Result.Sort([](const FBuildingLightData& A, const FBuildingLightData& B) { return A.LightID < B.LightID; });
    return Result;
}

bool UTableManagerSubsystem::IsFullyInitialized() const
{
    // 필수 DataTable들이 로드되었는지 확인
    bool bDataTablesValid = InteractableDataTable != nullptr &&
                            BuildingDataTable != nullptr &&
                            WidgetDataTable != nullptr &&
                            BuildableDataTable != nullptr;

    // 필수 TMap들이 초기화되었는지 확인
    bool bTablesPopulated = InteractableTable.Num() > 0 &&
                            BuildingTable.Num() > 0 &&
                            WidgetTable.Num() > 0 &&
                            BuildTable.Num() > 0;

    bool bIsInitialized = bDataTablesValid && bTablesPopulated;

    if (!bIsInitialized)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] Not fully initialized - DataTables: %s, Core tables: %s"),
            bDataTablesValid ? TEXT("Valid") : TEXT("Invalid"),
            bTablesPopulated ? TEXT("Populated") : TEXT("Empty"));
    }

    return bIsInitialized;
}

// ========== Decoration Card Table ==========

void UTableManagerSubsystem::InitializeDecorationCardTable()
{
    if (!DecorationCardDataTable)
    {
        UE_LOG(LogTemp, Error, TEXT("[TableManagerSubsystem] DecorationCardDataTable is NULL"));
        return;
    }

    DecorationCardTable.Empty();

    TArray<FName> RowNames = DecorationCardDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FDecorationCardTable* Row = DecorationCardDataTable->FindRow<FDecorationCardTable>(RowName, TEXT(""));
        if (Row)
        {
            Row->RowName = RowName;  // RowName 저장
            DecorationCardTable.Add(RowName, *Row);
        }
    }
}

void UTableManagerSubsystem::InitializeDecorationCatalog()
{
    DecorationCatalog.Empty();
    if (!DecorationCatalogDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_DecorationCatalog is missing"));
        return;
    }
    for (const FName RowName : DecorationCatalogDataTable->GetRowNames())
    {
        if (const FDecorationCatalogRow* Row = DecorationCatalogDataTable->FindRow<FDecorationCatalogRow>(RowName, TEXT("DecorationCatalog")))
            DecorationCatalog.Add(RowName, *Row);
    }
}

TArray<FDecorationCardTable> UTableManagerSubsystem::GetDecorationCardInfos() const
{
    TArray<FDecorationCardTable> Result;
    for (const auto& Pair : DecorationCardTable)
    {
        Result.Add(Pair.Value);
    }
    return Result;
}

TArray<FDecorationCardTable> UTableManagerSubsystem::GetDecorationCardsByCategory(EDecorationCategory Category) const
{
    TArray<FDecorationCardTable> Result;
    for (const auto& Pair : DecorationCardTable)
    {
        if (Pair.Value.Category == Category)
        {
            Result.Add(Pair.Value);
        }
    }
    return Result;
}

TArray<FDecorationCardTable> UTableManagerSubsystem::GetDecorationCardsBySurface(EDecorationSurface Surface) const
{
    TArray<FDecorationCardTable> Result;
    for (const auto& Pair : DecorationCardTable)
    {
        if (Pair.Value.AllowedSurface == Surface)
        {
            Result.Add(Pair.Value);
        }
    }
    return Result;
}

FDecorationCardTable UTableManagerSubsystem::GetDecorationCardInfo(FName RowName, bool& bOutSuccess) const
{
    const FDecorationCardTable* Found = DecorationCardTable.Find(RowName);
    if (Found)
    {
        bOutSuccess = true;
        return *Found;
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] DecorationCardInfo not found: %s"), *RowName.ToString());
    bOutSuccess = false;
    return FDecorationCardTable();
}

// ========== Decoration Data Table ==========

void UTableManagerSubsystem::InitializeDecorationDataTable()
{
    if (!DecorationDataDataTable)
    {
        UE_LOG(LogTemp, Error, TEXT("[TableManagerSubsystem] DecorationDataDataTable is NULL"));
        return;
    }

    DecorationDataTable.Empty();

    TArray<FName> RowNames = DecorationDataDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FDecorationData* Row = DecorationDataDataTable->FindRow<FDecorationData>(RowName, TEXT(""));
        if (Row)
        {
            DecorationDataTable.Add(RowName, *Row);
        }
    }
}

FDecorationData UTableManagerSubsystem::GetDecorationData(FName RowName, bool& bOutSuccess) const
{
    const FDecorationData* Found = DecorationDataTable.Find(RowName);
    if (Found)
    {
        bOutSuccess = true;
        return *Found;
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] DecorationData not found: %s"), *RowName.ToString());
    bOutSuccess = false;
    return FDecorationData();
}

// ========== Workstation Card Table ==========

void UTableManagerSubsystem::InitializeWorkstationCardTable()
{
    if (!WorkstationCardDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] WorkstationCardDataTable is NULL - DataTable may not exist yet"));
        return;
    }

    WorkstationCardTable.Empty();

    TArray<FName> RowNames = WorkstationCardDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FWorkstationCardTable* Row = WorkstationCardDataTable->FindRow<FWorkstationCardTable>(RowName, TEXT(""));
        if (Row)
        {
            Row->RowName = RowName;
            WorkstationCardTable.Add(RowName, *Row);
        }
    }
}

TArray<FWorkstationCardTable> UTableManagerSubsystem::GetWorkstationCardInfos() const
{
    TArray<FWorkstationCardTable> Result;
    for (const auto& Pair : WorkstationCardTable)
    {
        Result.Add(Pair.Value);
    }
    return Result;
}

FWorkstationCardTable UTableManagerSubsystem::GetWorkstationCardInfo(FName RowName, bool& bOutSuccess) const
{
    const FWorkstationCardTable* Found = WorkstationCardTable.Find(RowName);
    if (Found)
    {
        bOutSuccess = true;
        return *Found;
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] WorkstationCardInfo not found: %s"), *RowName.ToString());
    bOutSuccess = false;
    return FWorkstationCardTable();
}

TArray<FWorkstationCardTable> UTableManagerSubsystem::GetWorkstationCardsByType(EWorkstationType InWorkstationType) const
{
    TArray<FWorkstationCardTable> Result;
    for (const auto& Pair : WorkstationCardTable)
    {
        if (Pair.Value.WorkstationType == InWorkstationType)
        {
            Result.Add(Pair.Value);
        }
    }
    return Result;
}

// ========== Workstation Item Skin Table ==========

void UTableManagerSubsystem::InitializeWorkstationSetupLevelTable()
{
    WorkstationSetupLevelTable.Empty();
    if (!WorkstationSetupLevelDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] DT_WorkstationSetupLevel is missing"));
        return;
    }

    for (const FName& RowName : WorkstationSetupLevelDataTable->GetRowNames())
    {
        const FComputerSetupLevelData* Row =
            WorkstationSetupLevelDataTable->FindRow<FComputerSetupLevelData>(RowName, TEXT("Workstation setup cache"));
        if (!Row)
        {
            UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] Invalid workstation setup row: %s"), *RowName.ToString());
            continue;
        }

        FString ValidationError;
        if (!Row->IsValidConfiguration(&ValidationError))
        {
            UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] Rejected workstation setup row %s: %s"),
                *RowName.ToString(), *ValidationError);
            continue;
        }

        // 기대 이름은 리플렉션에서 직접 얻는다 — "Level%d" 로 재구성하면 Level6Twin 처럼 순번 밖 이름이 탈락한다
        const UEnum* LevelEnum = StaticEnum<EComputerSetupLevel>();
        const FString ExpectedRowName = LevelEnum
            ? LevelEnum->GetNameStringByValue(static_cast<int64>(Row->Level))
            : FString();
        if (ExpectedRowName.IsEmpty() || RowName != FName(*ExpectedRowName)
            || WorkstationSetupLevelTable.Contains(Row->Level))
        {
            UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] Duplicate or mismatched workstation setup row: %s (expected %s)"),
                *RowName.ToString(), *ExpectedRowName);
            continue;
        }

        WorkstationSetupLevelTable.Add(Row->Level, *Row);
    }

    // Max 는 마지막 선언이라 그 값이 곧 실제 레벨 행 수(외형 변형 포함)다
    const int32 ExpectedLevelCount = static_cast<int32>(EComputerSetupLevel::Max);
    if (WorkstationSetupLevelTable.Num() != ExpectedLevelCount)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] Workstation setup table has %d/%d valid rows"),
            WorkstationSetupLevelTable.Num(), ExpectedLevelCount);
    }
}

const FComputerSetupLevelData* UTableManagerSubsystem::FindWorkstationSetupLevelData(
    EComputerSetupLevel Level) const
{
    const FComputerSetupLevelData* Found = WorkstationSetupLevelTable.Find(Level);
    if (!Found)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] Workstation setup Level%d not found"),
            static_cast<int32>(Level) + 1);
    }
    return Found;
}

void UTableManagerSubsystem::InitializeWorkstationUpgradeTable()
{
    WorkstationUpgradeTable.Empty();
    if (!WorkstationUpgradeDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] DT_WorkstationUpgrade is missing"));
        return;
    }

    const UEnum* TypeEnum = StaticEnum<EWorkstationUpgradeType>();
    bool bRejected = false;
    for (const FName& RowName : WorkstationUpgradeDataTable->GetRowNames())
    {
        const FWorkstationUpgradeDefinition* Row = WorkstationUpgradeDataTable->FindRow<FWorkstationUpgradeDefinition>(
            RowName, TEXT("Workstation upgrade cache"));
        const FString ExpectedName = Row && TypeEnum
            ? TypeEnum->GetNameStringByValue(static_cast<int64>(Row->Type)) : FString();
        if (!Row || !Row->IsValidConfiguration() || RowName != FName(*ExpectedName)
            || WorkstationUpgradeTable.Contains(Row->Type))
        {
            UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] Invalid or duplicate workstation upgrade row: %s"),
                *RowName.ToString());
            bRejected = true;
            continue;
        }
        WorkstationUpgradeTable.Add(Row->Type, *Row);
    }
    if (bRejected || WorkstationUpgradeTable.Num() != static_cast<int32>(EWorkstationUpgradeType::Count))
    {
        UE_LOG(LogTemp, Error, TEXT("[TableManagerSubsystem] Workstation upgrades require one valid row per upgrade type"));
        WorkstationUpgradeTable.Empty();
    }
}

const FWorkstationUpgradeDefinition* UTableManagerSubsystem::FindWorkstationUpgradeDefinition(
    EWorkstationUpgradeType Type) const
{
    return WorkstationUpgradeTable.Find(Type);
}

// UI Icon Data
void UTableManagerSubsystem::InitializeUIIconTable()
{
    if (!UIIconDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] UIIconDataTable is not set!"));
        return;
    }
    if (!TableManagerRowStructMatches<FUIIconData>(UIIconDataTable, TEXT("UIIconDataTable")))
    {
        return;
    }

    const TMap<FName, uint8*>& RowMap = UIIconDataTable->GetRowMap();
    for (const auto& Pair : RowMap)
    {
        FName RowName = Pair.Key;
        FUIIconData* Row = reinterpret_cast<FUIIconData*>(Pair.Value);

        if (Row)
        {
            UIIconTable.Add(RowName, *Row);
            UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] UIIcon Loaded: %s (Category: %d)"),
                *RowName.ToString(), (int32)Row->Category);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] UIIconTable Initialized (%d entries)"), UIIconTable.Num());
}

FUIIconData UTableManagerSubsystem::GetUIIconData(FName RowName, bool& bOutSuccess) const
{
    const FUIIconData* Found = UIIconTable.Find(RowName);
    if (Found)
    {
        bOutSuccess = true;
        return *Found;
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] UIIconData not found: %s"), *RowName.ToString());
    bOutSuccess = false;
    return FUIIconData();
}

TArray<FUIIconData> UTableManagerSubsystem::GetUIIconsByCategory(EUIIconCategory Category) const
{
    TArray<FUIIconData> Result;

    for (const auto& Pair : UIIconTable)
    {
        if (Pair.Value.Category == Category)
        {
            Result.Add(Pair.Value);
        }
    }

    return Result;
}

// ========== Money VFX Table ==========

// ========== Game Project Table ==========

void UTableManagerSubsystem::InitializeGameProjectTable()
{
    GameProjectTable.Empty();
    AllProjectTable.Empty();
    ProjectsByCompanyType.Empty();

    // 테이블 포인터 자체를 산업의 진실 소스로 사용. Row->CompanyType은 보조 필드로만 취급.
    // CSV re-import 누락 등으로 Row->CompanyType이 stale해도 테이블 기준으로 올바른 복합키 구성.
    struct FTableCompanyPair
    {
        UDataTable* Table;
        ECompanyType Company;
    };
    const FTableCompanyPair AllTables[] = {
        { GameProjectDataTable,             ECompanyType::Game           },
        { ProjectDataTable_Electronics,  ECompanyType::Electronics },
        { ProjectDataTable_Automobile,      ECompanyType::Automobile     },
        { ProjectDataTable_Semiconductor,   ECompanyType::Semiconductor  },
        { ProjectDataTable_Finance,         ECompanyType::Finance        },
        { ProjectDataTable_IT,              ECompanyType::IT             },
    };

    int32 MismatchCount = 0;
    for (const FTableCompanyPair& Pair : AllTables)
    {
        UDataTable* Table = Pair.Table;
        const ECompanyType TableCompany = Pair.Company;
        if (!Table) continue;

        for (const FName& RowName : Table->GetRowNames())
        {
            const FProjectData* Row = Table->FindRow<FProjectData>(RowName, TEXT("InitializeGameProjectTable"));
            if (!Row) continue;

            FProjectData Entry = *Row;
            if (Entry.CompanyType != TableCompany)
            {
                // CSV/uasset 불일치 탐지 — 테이블 기준으로 보정하여 저장
                ++MismatchCount;
                Entry.CompanyType = TableCompany;
            }

            // 복합키 (TableCompany, ProjectIndex) — 항상 테이블 기준으로 저장
            const FIntPoint Key(static_cast<int32>(TableCompany), Entry.ProjectIndex);
            AllProjectTable.Add(Key, Entry);

            // 레거시: Game 산업만 ProjectIndex 단일키로도 유지
            if (TableCompany == ECompanyType::Game)
            {
                GameProjectTable.Add(Entry.ProjectIndex, Entry);
            }
        }
    }

    // 산업별 목록은 복합키로 덮어쓴 최종 행 기준으로 한 번만 만든다
    for (const TPair<FIntPoint, FProjectData>& Pair : AllProjectTable)
    {
        ProjectsByCompanyType.FindOrAdd(Pair.Value.CompanyType).Add(Pair.Value);
    }
    for (TPair<ECompanyType, TArray<FProjectData>>& Pair : ProjectsByCompanyType)
    {
        Pair.Value.Sort([](const FProjectData& A, const FProjectData& B) {
            return A.ProjectIndex < B.ProjectIndex;
        });
    }

    if (MismatchCount > 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] Row CompanyType 불일치 %d건 발견 — 테이블 기준으로 보정. CSV re-import 권장"),
            MismatchCount);
    }
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] GameProjectTable=%d entries (Game), AllProjectTable=%d entries (All)"),
        GameProjectTable.Num(), AllProjectTable.Num());
}

FProjectData UTableManagerSubsystem::GetGameProjectData(int32 ProjectIndex, bool& bOutSuccess) const
{
    const FProjectData* Found = GameProjectTable.Find(ProjectIndex);
    if (Found)
    {
        bOutSuccess = true;
        return *Found;
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] GameProjectData not found for ProjectIndex: %d"), ProjectIndex);
    bOutSuccess = false;
    return FProjectData();
}

FProjectData UTableManagerSubsystem::GetGameProjectDataByStage(int32 StageNumber, bool& bOutSuccess) const
{
    // Stage 1~4 → Project 1, Stage 5~8 → Project 2, ...
    int32 ProjectIndex = ((StageNumber - 1) / 4) + 1;
    return GetGameProjectData(ProjectIndex, bOutSuccess);
}

FProjectData UTableManagerSubsystem::GetProjectData(ECompanyType CompanyType, int32 ProjectIndex, bool& bOutSuccess) const
{
    const FIntPoint Key(static_cast<int32>(CompanyType), ProjectIndex);
    if (const FProjectData* Found = AllProjectTable.Find(Key))
    {
        bOutSuccess = true;
        return *Found;
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] ProjectData not found for Company=%d, ProjectIndex=%d"),
        static_cast<int32>(CompanyType), ProjectIndex);
    bOutSuccess = false;
    return FProjectData();
}

FProjectData UTableManagerSubsystem::ResolveProjectData(int32 ProjectIndex, bool& bOutSuccess) const
{
    ECompanyType CompanyType = ECompanyType::None;
    if (UCGGameInstance* GI = UCGGameInstance::GetInstance())
    {
        CompanyType = GI->GetCurrentBuildingCompanyType();
    }
    if (CompanyType == ECompanyType::None)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] ResolveProjectData: 현재 빌딩 CompanyType 미확정 (ProjectIndex=%d)"), ProjectIndex);
        bOutSuccess = false;
        return FProjectData();
    }
    return GetProjectData(CompanyType, ProjectIndex, bOutSuccess);
}

TArray<FProjectData> UTableManagerSubsystem::GetProjectsByCompanyType(ECompanyType CompanyType) const
{
    return GetProjectsByCompanyTypeRef(CompanyType);
}

const TArray<FProjectData>& UTableManagerSubsystem::GetProjectsByCompanyTypeRef(ECompanyType CompanyType) const
{
    static const TArray<FProjectData> NoProjects;
    const TArray<FProjectData>* Found = ProjectsByCompanyType.Find(CompanyType);
    return Found ? *Found : NoProjects;
}

// ========== Trade Order Balance Table ==========

void UTableManagerSubsystem::InitializeTradeOrderBalanceTable()
{
    // 단일 row "Default" 만 사용. row 없으면 struct 기본값(헤더에 정의) 그대로 유지.
    if (!TradeOrderBalanceDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] TradeOrderBalanceDataTable is NULL - using struct defaults"));
        return;
    }

    if (const FTradeOrderBalanceData* Row = TradeOrderBalanceDataTable->FindRow<FTradeOrderBalanceData>(
        FName(TEXT("Default")), TEXT("InitializeTradeOrderBalanceTable")))
    {
        TradeOrderBalanceCache = *Row;
        UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] TradeOrderBalance loaded (TierWeightBase=%.2f, MaxActive=%d/%d/%d)"),
            TradeOrderBalanceCache.TierWeightBase,
            TradeOrderBalanceCache.MaxActive_Normal,
            TradeOrderBalanceCache.MaxActive_Urgent,
            TradeOrderBalanceCache.MaxActive_VIP);
    }
}

// ========== Market Balance Table ==========

void UTableManagerSubsystem::InitializeMarketBalanceTable()
{
    // 단일 row "Default" 가 단일 진실 소스. 누락 = 설정 오류이므로 조용히 넘기지 않고 loud failure.
    if (!ensureMsgf(MarketBalanceDataTable != nullptr,
        TEXT("[TableManagerSubsystem] DT_MarketBalance 누락 - /Game/CompanyGrowth/Table/Balance/DT_MarketBalance 임포트 필요")))
    {
        return;
    }

    const FMarketBalanceData* Row = MarketBalanceDataTable->FindRow<FMarketBalanceData>(
        FName(TEXT("Default")), TEXT("InitializeMarketBalanceTable"));
    if (!ensureMsgf(Row != nullptr,
        TEXT("[TableManagerSubsystem] DT_MarketBalance 'Default' row 누락")))
    {
        return;
    }

    MarketBalanceCache = *Row;
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] MarketBalance loaded (BaseMul=%.3f, Coef=%.2f, PivotMC=%lld, MaxMul=%.2f)"),
        MarketBalanceCache.BaseMul,
        MarketBalanceCache.Coef,
        MarketBalanceCache.PivotMC,
        MarketBalanceCache.MaxMul);
}

// ========== Instant Finish Balance Table ==========
void UTableManagerSubsystem::InitializeAccelerationTicketTable()
{
    AccelerationTicketCache.Reset();
    const FAccelerationTicketTable* Row = AccelerationTicketDataTable
        ? AccelerationTicketDataTable->FindRow<FAccelerationTicketTable>(TEXT("Minute"), TEXT("AccelerationTicket")) : nullptr;
    if (!Row || !FMath::IsFinite(Row->SecondsPerTicket) || Row->SecondsPerTicket <= 0.0 ||
        Row->DisplayName.IsEmpty() || Row->Icon.IsNull())
    {
        UE_LOG(LogTemp, Error, TEXT("[TableManagerSubsystem] DT_AccelerationTicket.Minute missing or invalid"));
        return;
    }
    AccelerationTicketCache = *Row;
}

bool UTableManagerSubsystem::GetAccelerationTicket(FAccelerationTicketTable& OutData) const
{
    if (!AccelerationTicketCache.IsSet()) return false;
    OutData = AccelerationTicketCache.GetValue();
    return true;
}

bool UTableManagerSubsystem::GetInstantFinishBalance(FName FacilityType, FInstantFinishBalanceTable& OutData) const
{
    const FInstantFinishBalanceTable* Row = InstantFinishBalanceCache.Find(FacilityType);
    if (!Row)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] Instant finish row missing: %s"), *FacilityType.ToString());
        return false;
    }
    OutData = *Row;
    return true;
}

void UTableManagerSubsystem::InitializeInstantFinishBalanceTable()
{
    InstantFinishBalanceCache.Empty();
    if (!InstantFinishBalanceDataTable)
    {
        UE_LOG(LogTemp, Error, TEXT("[TableManagerSubsystem] DT_InstantFinishBalance missing"));
        return;
    }
    for (const FName RowName : InstantFinishBalanceDataTable->GetRowNames())
    {
        const FInstantFinishBalanceTable* Row = InstantFinishBalanceDataTable->FindRow<FInstantFinishBalanceTable>(
            RowName, TEXT("InitializeInstantFinishBalanceTable"));
        if (!Row || !FMath::IsFinite(Row->SecondsPerDiamond) || Row->SecondsPerDiamond <= 0.0 ||
            Row->MaxCost <= 0 || Row->MaxDiscountBasisPoints < 0 || Row->MaxDiscountBasisPoints >= 10000)
        {
            UE_LOG(LogTemp, Error, TEXT("[TableManagerSubsystem] Invalid instant finish row: %s"), *RowName.ToString());
            continue;
        }
        InstantFinishBalanceCache.Add(RowName, *Row);
    }
}

// ========== VFX Table ==========

void UTableManagerSubsystem::InitializeVFXTable()
{
    if (!VFXDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] VFXDataTable is NULL - DataTable may not exist yet"));
        return;
    }

    VFXTable.Empty();

    TArray<FName> RowNames = VFXDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FVFXTableRow* Row = VFXDataTable->FindRow<FVFXTableRow>(RowName, TEXT("InitializeVFXTable"));
        if (Row && Row->VFXType != EVFXType::None)
        {
            VFXTable.Add(Row->VFXType, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] VFXTable Initialized (%d entries)"), VFXTable.Num());
}

FVFXTableRow UTableManagerSubsystem::GetVFXData(EVFXType VFXType, bool& bOutSuccess) const
{
    const FVFXTableRow* Found = VFXTable.Find(VFXType);
    if (Found)
    {
        bOutSuccess = true;
        return *Found;
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] VFX not found for type: %d"), static_cast<int32>(VFXType));
    bOutSuccess = false;
    return FVFXTableRow();
}

UNiagaraSystem* UTableManagerSubsystem::GetVFXAsset(EVFXType VFXType)
{
    const FVFXTableRow* Found = VFXTable.Find(VFXType);
    if (Found && !Found->VFXAsset.IsNull())
    {
        return Found->VFXAsset.LoadSynchronous();
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] VFX asset not found for type: %d"), static_cast<int32>(VFXType));
    return nullptr;
}


void UTableManagerSubsystem::InitializeTierUnlockTable()
{
    if (!TierUnlockDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] TierUnlockDataTable is nullptr! 강화 해금이 전부 잠긴다."));
        return;
    }

    TierUnlockTable.Empty();

    TArray<FName> RowNames = TierUnlockDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FTierUnlockData* Row = TierUnlockDataTable->FindRow<FTierUnlockData>(RowName, TEXT("InitializeTierUnlockTable"));
        if (!Row)
        {
            UE_LOG(LogTemp, Warning, TEXT("[TableManager] TierUnlock Row '%s' → FindRow FAILED (wrong RowStruct?)"),
                *RowName.ToString());
            continue;
        }

        const int32 Tier = FCString::Atoi(*RowName.ToString());
        if (Tier <= 0)
        {
            UE_LOG(LogTemp, Warning, TEXT("[TableManager] TierUnlock Row '%s' → Invalid tier (parsed as %d), SKIPPED"),
                *RowName.ToString(), Tier);
            continue;
        }

        TierUnlockTable.Add(Tier, *Row);
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] TierUnlock Table Initialized (%d entries)"), TierUnlockTable.Num());
}

FTierUnlockData UTableManagerSubsystem::GetTierUnlockData(int32 Tier, bool& bOutSuccess) const
{
    if (const FTierUnlockData* Found = TierUnlockTable.Find(Tier))
    {
        bOutSuccess = true;
        return *Found;
    }
    bOutSuccess = false;
    return FTierUnlockData();
}

TArray<EBuildingEnhancementType> UTableManagerSubsystem::GetUnlockedEnhancementsUpToTier(int32 Tier) const
{
    TArray<EBuildingEnhancementType> Result;
    for (int32 T = 1; T <= Tier; ++T)
    {
        if (const FTierUnlockData* Found = TierUnlockTable.Find(T))
        {
            for (EBuildingEnhancementType Type : Found->UnlockedEnhancements)
            {
                Result.AddUnique(Type);
            }
        }
    }
    return Result;
}


// ========== Country Info ==========

void UTableManagerSubsystem::InitializeCountryInfoTable()
{
    if (!CountryInfoDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] CountryInfoDataTable is NULL - DataTable may not exist yet"));
        return;
    }

    CountryInfoTable.Empty();

    TArray<FName> RowNames = CountryInfoDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FCountryInfoTable* Row = CountryInfoDataTable->FindRow<FCountryInfoTable>(RowName, TEXT("InitializeCountryInfoTable"));
        if (Row && Row->CountryType != ECountryType::None)
        {
            CountryInfoTable.Add(Row->CountryType, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] CountryInfoTable Initialized (%d entries)"), CountryInfoTable.Num());
}

FCountryInfoTable UTableManagerSubsystem::GetCountryInfo(ECountryType CountryType, bool& bOutSuccess) const
{
    if (const FCountryInfoTable* Found = CountryInfoTable.Find(CountryType))
    {
        bOutSuccess = true;
        return *Found;
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] CountryInfo not found for type: %d"), static_cast<int32>(CountryType));
    bOutSuccess = false;
    return FCountryInfoTable();
}

TArray<FCountryInfoTable> UTableManagerSubsystem::GetAllCountryInfos() const
{
    TArray<FCountryInfoTable> Out;
    Out.Reserve(CountryInfoTable.Num());
    for (const TPair<ECountryType, FCountryInfoTable>& Pair : CountryInfoTable)
    {
        Out.Add(Pair.Value);
    }
    return Out;
}

// ========== Mission ==========

void UTableManagerSubsystem::InitializeMissionTable()
{
    if (!MissionDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] MissionDataTable is NULL - DataTable may not exist yet"));
        return;
    }

    MissionTable.Empty();

    TArray<FName> RowNames = MissionDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FMissionTable* Row = MissionDataTable->FindRow<FMissionTable>(RowName, TEXT("InitializeMissionTable"));
        if (Row)
        {
            if (Row->GuideLines.Num() != Row->MentorLines.Num())
            {
                UE_LOG(LogTemp, Warning, TEXT("[TableManager] Mission '%s': GuideLines/MentorLines count mismatch (%d/%d); reimport DT_Mission"),
                    *RowName.ToString(), Row->GuideLines.Num(), Row->MentorLines.Num());
            }
            MissionTable.Add(RowName, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] MissionTable Initialized (%d entries)"), MissionTable.Num());
}

FMissionTable UTableManagerSubsystem::GetMissionData(FName MissionID, bool& bOutSuccess) const
{
    if (const FMissionTable* Found = MissionTable.Find(MissionID))
    {
        bOutSuccess = true;
        return *Found;
    }

    bOutSuccess = false;
    return FMissionTable();
}

void UTableManagerSubsystem::InitializeGoalTable()
{
    GoalDataMap.Empty();
    GoalRowOrder.Empty();
    if (!GoalDataTable)
    {
        // 에셋은 Task 10 에디터 스크립트가 생성 — 그 전까진 빈 맵 (보드가 조용히 빈 상태)
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_Goal 미로드 — 미션판 데이터 없음"));
        return;
    }
    for (const FName RowName : GoalDataTable->GetRowNames())
    {
        if (const FGoalTable* Row = GoalDataTable->FindRow<FGoalTable>(
            RowName, TEXT("InitializeGoalTable"), /*bWarnIfRowMissing=*/false))
        {
            GoalDataMap.Add(RowName, *Row);
            GoalRowOrder.Add(RowName);
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_Goal 행 로드 실패: %s"), *RowName.ToString());
        }
    }
}

void UTableManagerSubsystem::InitializeQuestTables()
{
    QuestDataMap.Empty();
    QuestRowOrder.Empty();
    if (!QuestDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_Quest 미로드 — 퀘스트 데이터 없음"));
    }
    else
    {
        for (const FName RowName : QuestDataTable->GetRowNames())
        {
            if (const FQuestTable* Row = QuestDataTable->FindRow<FQuestTable>(RowName, TEXT("InitializeQuestTables"), false))
            {
                for (const FMissionReward& Reward : Row->Rewards)
                {
                    // 보상에 Money 금지 (스펙 §0.5) — 데이터 실수를 로드 시점에 크게 알린다
                    ensureMsgf(Reward.ResourceType != EResourceType::Money, TEXT("DT_Quest %s: Money reward is forbidden"), *RowName.ToString());
                }
                QuestDataMap.Add(RowName, *Row);
                QuestRowOrder.Add(RowName);
            }
        }
    }
    UE_LOG(LogTemp, Log, TEXT("[TableManager] DT_Quest %d행 로드"), QuestDataMap.Num());
}

bool UTableManagerSubsystem::GetQuestData(const FName& RowName, FQuestTable& OutData) const
{
    if (const FQuestTable* Found = QuestDataMap.Find(RowName))
    {
        OutData = *Found;
        return true;
    }
    return false;
}

void UTableManagerSubsystem::InitializeSideContentTables()
{
    CompanyFeatureUnlockMap.Empty();
    BusinessTripCardMap.Empty();
    BusinessTripCardOrder.Empty();
    SideDungeonLootMap.Empty();
    TrainingCourseBands.Empty();
    TrainingTopicsByCompany.Empty();
    SkylineFloorBands.Empty();
    SkylineTowers.Empty();
    SkylineTowerOrder.Empty();
    SkylineTenants.Empty();
    SkylineTenantOrder.Empty();

    if (CompanyFeatureUnlockDataTable)
    {
        for (const FName RowName : CompanyFeatureUnlockDataTable->GetRowNames())
        {
            if (const FCompanyFeatureUnlockTable* Row = CompanyFeatureUnlockDataTable->FindRow<FCompanyFeatureUnlockTable>(RowName, TEXT("InitializeSideContentTables"), false))
            {
                CompanyFeatureUnlockMap.Add(RowName, *Row);
            }
        }
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_CompanyFeatureUnlock is missing; company features stay locked."));
    }

    // 에셋이 아직 없으면 조용히 빈 표로 둔다 — 사이드 컨텐츠 진입은 HQ 게이트가 먼저 막는다
    if (BusinessTripCardDataTable)
    {
        for (const FName RowName : BusinessTripCardDataTable->GetRowNames())
        {
            if (const FBusinessTripCardTable* Row = BusinessTripCardDataTable->FindRow<FBusinessTripCardTable>(RowName, TEXT("InitializeSideContentTables"), false))
            {
                BusinessTripCardMap.Add(RowName, *Row);
                BusinessTripCardOrder.Add(RowName);
            }
        }
    }

    if (SideDungeonLootDataTable)
    {
        for (const FName RowName : SideDungeonLootDataTable->GetRowNames())
        {
            if (const FSideDungeonLootRow* Row = SideDungeonLootDataTable->FindRow<FSideDungeonLootRow>(RowName, TEXT("InitializeSideContentTables"), false))
            {
                if (Row->TableKey.IsNone()) continue;
                SideDungeonLootMap.FindOrAdd(Row->TableKey).Add(*Row);
            }
        }
    }

    if (TrainingCourseDataTable)
    {
        for (const FName RowName : TrainingCourseDataTable->GetRowNames())
        {
            if (const FTrainingCourseRow* Row = TrainingCourseDataTable->FindRow<FTrainingCourseRow>(RowName, TEXT("InitializeSideContentTables"), false))
            {
                TrainingCourseBands.Add(*Row);
            }
        }
        // 밴드 조회가 선형이라 정렬해 두면 경계가 겹쳐도 앞선 밴드가 이긴다
        TrainingCourseBands.Sort([](const FTrainingCourseRow& A, const FTrainingCourseRow& B) { return A.MinCourse < B.MinCourse; });
    }

    if (TrainingTopicDataTable)
    {
        for (const FName RowName : TrainingTopicDataTable->GetRowNames())
        {
            if (const FTrainingTopicRow* Topic = TrainingTopicDataTable->FindRow<FTrainingTopicRow>(RowName, TEXT("InitializeSideContentTables"), false))
            {
                if (Topic->CompanyType == ECompanyType::None || Topic->CompanyType == ECompanyType::Max || Topic->Sequence < 1)
                {
                    UE_LOG(LogTemp, Warning, TEXT("[TableManager] Invalid training topic row: %s"), *RowName.ToString());
                    continue;
                }
                TrainingTopicsByCompany.FindOrAdd(Topic->CompanyType).Add(*Topic);
            }
        }
        for (auto& Pair : TrainingTopicsByCompany)
        {
            Pair.Value.Sort([](const FTrainingTopicRow& A, const FTrainingTopicRow& B)
            {
                return A.Sequence < B.Sequence;
            });
            for (int32 Index = 0; Index < Pair.Value.Num(); ++Index)
            {
                if (Pair.Value[Index].Sequence != Index + 1)
                {
                    UE_LOG(LogTemp, Warning, TEXT("[TableManager] Training topic sequence is incomplete for company %d"), static_cast<int32>(Pair.Key));
                    Pair.Value.Empty();
                    break;
                }
            }
        }
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_TrainingTopic is missing."));
    }

    if (SkylineFloorDataTable)
    {
        for (const FName RowName : SkylineFloorDataTable->GetRowNames())
        {
            if (const FSkylineFloorRow* Row = SkylineFloorDataTable->FindRow<FSkylineFloorRow>(RowName, TEXT("InitializeSideContentTables"), false))
            {
                SkylineFloorBands.Add(*Row);
            }
        }
        SkylineFloorBands.Sort([](const FSkylineFloorRow& A, const FSkylineFloorRow& B) { return A.MinFloor < B.MinFloor; });
    }

    if (SkylineTowerDataTable)
    {
        for (const FName RowName : SkylineTowerDataTable->GetRowNames())
        {
            if (const FSkylineTowerRow* Row = SkylineTowerDataTable->FindRow<FSkylineTowerRow>(RowName, TEXT("InitializeSideContentTables"), false))
            {
                SkylineTowers.Add(RowName, *Row);
                SkylineTowerOrder.Add(RowName);
            }
        }
        SkylineTowerOrder.StableSort([this](const FName& A, const FName& B)
        {
            return SkylineTowers[A].SortOrder < SkylineTowers[B].SortOrder;
        });
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_SkylineTower is missing."));
    }

    if (SkylineTenantDataTable)
    {
        for (const FName RowName : SkylineTenantDataTable->GetRowNames())
        {
            if (const FSkylineTenantRow* Row = SkylineTenantDataTable->FindRow<FSkylineTenantRow>(RowName, TEXT("InitializeSideContentTables"), false))
            {
                SkylineTenants.Add(RowName, *Row);
                SkylineTenantOrder.Add(RowName);
            }
        }
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_SkylineTenant is missing."));
    }
}

bool UTableManagerSubsystem::GetBusinessTripCard(const FName& CardKey, FBusinessTripCardTable& OutData) const
{
    if (const FBusinessTripCardTable* Found = BusinessTripCardMap.Find(CardKey))
    {
        OutData = *Found;
        return true;
    }
    return false;
}

const FTrainingCourseRow* UTableManagerSubsystem::FindTrainingCourseBand(int32 Course) const
{
    for (const FTrainingCourseRow& Band : TrainingCourseBands)
    {
        if (Course >= Band.MinCourse && Course <= Band.MaxCourse) return &Band;
    }
    return nullptr;
}

int32 UTableManagerSubsystem::GetTrainingMaxCourse() const
{
    int32 Max = 0;
    for (const FTrainingCourseRow& Band : TrainingCourseBands) Max = FMath::Max(Max, Band.MaxCourse);
    return Max;
}

const FSkylineFloorRow* UTableManagerSubsystem::FindSkylineFloorBand(int32 Floor) const
{
    for (const FSkylineFloorRow& Band : SkylineFloorBands)
    {
        if (Floor >= Band.MinFloor && Floor <= Band.MaxFloor) return &Band;
    }
    return nullptr;
}

int32 UTableManagerSubsystem::GetSkylineMaxFloor() const
{
    int32 Max = 0;
    for (const FSkylineFloorRow& Band : SkylineFloorBands) Max = FMath::Max(Max, Band.MaxFloor);
    return Max;
}

TArray<FName> UTableManagerSubsystem::GetSkylineTenantKeys(ECompanyType Industry) const
{
    if (Industry == ECompanyType::None) return SkylineTenantOrder;

    TArray<FName> Keys;
    for (const FName& Key : SkylineTenantOrder)
    {
        const ECompanyType RowIndustry = SkylineTenants[Key].Industry;
        if (RowIndustry == ECompanyType::None || RowIndustry == Industry) Keys.Add(Key);
    }
    return Keys;
}

const TArray<FSideDungeonLootRow>& UTableManagerSubsystem::GetSideDungeonLootRows(const FName& TableKey) const
{
    static const TArray<FSideDungeonLootRow> Empty;
    const TArray<FSideDungeonLootRow>* Found = SideDungeonLootMap.Find(TableKey);
    return Found ? *Found : Empty;
}

void UTableManagerSubsystem::InitializeAttendanceTable()
{
    AttendanceRows.Empty();
    if (!AttendanceDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_Attendance 미로드 — 출석 보상표 없음"));
        return;
    }
    for (const FName RowName : AttendanceDataTable->GetRowNames())
    {
        if (const FAttendanceTable* Row = AttendanceDataTable->FindRow<FAttendanceTable>(RowName, TEXT("InitializeAttendanceTable"), false))
        {
            // Day 가 키라 범위 밖/중복이면 순환에 빈 칸이 생긴다 — 로드 시점에 드러낸다
            if (Row->Day < 1 || Row->Day > FAttendanceRules::CycleLength)
            {
                UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_Attendance %s: Day=%d 가 1~%d 밖 — 건너뜀"), *RowName.ToString(), Row->Day, FAttendanceRules::CycleLength);
                continue;
            }
            if (AttendanceRows.Contains(Row->Day))
            {
                UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_Attendance %s: Day=%d 중복 — 뒤 행으로 덮어씀"), *RowName.ToString(), Row->Day);
            }
            for (const FMissionReward& Reward : Row->Rewards)
            {
                // 보상에 Money 금지 (스펙 §0.5) — 데이터 실수를 로드 시점에 크게 알린다
                ensureMsgf(Reward.ResourceType != EResourceType::Money, TEXT("DT_Attendance %s: Money reward is forbidden"), *RowName.ToString());
            }
            AttendanceRows.Add(Row->Day, *Row);
        }
    }
    if (AttendanceRows.Num() != FAttendanceRules::CycleLength)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_Attendance %d행 — %d행이어야 순환에 빈 칸이 없다"), AttendanceRows.Num(), FAttendanceRules::CycleLength);
    }
    UE_LOG(LogTemp, Log, TEXT("[TableManager] DT_Attendance %d행 로드"), AttendanceRows.Num());
}

bool UTableManagerSubsystem::GetAttendanceRow(int32 Day, FAttendanceTable& OutData) const
{
    if (const FAttendanceTable* Found = AttendanceRows.Find(Day))
    {
        OutData = *Found;
        return true;
    }
    return false;
}

void UTableManagerSubsystem::InitializeLiveOpsTables()
{
    LiveOpsEvents.Empty();
    LiveOpsNotices.Empty();
    LiveOpsMails.Empty();

    // 진행도 세이브가 Id 를 키로 쓰므로 표 안에서 Id 가 겹치면 진행이 덮인다
    TSet<FString> SeenEventIds;
    TSet<FString> SeenNoticeIds;
    TSet<FString> SeenMailIds;

    if (!LiveOpsEventDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_LiveOpsEvent 미로드 — 이벤트 기본값 없음"));
    }
    else
    {
        for (const FName RowName : LiveOpsEventDataTable->GetRowNames())
        {
            if (const FLiveOpsEventDef* Row = LiveOpsEventDataTable->FindRow<FLiveOpsEventDef>(RowName, TEXT("InitializeLiveOpsTables"), false))
            {
                ensureMsgf(!SeenEventIds.Contains(Row->Id), TEXT("DT_LiveOpsEvent %s: duplicate Id %s"), *RowName.ToString(), *Row->Id);
                SeenEventIds.Add(Row->Id);

                for (const FLiveOpsMilestone& Milestone : Row->Milestones)
                {
                    for (const FMissionReward& Reward : Milestone.Rewards)
                    {
                        // 보상에 Money 금지 (스펙 §0.5) — 데이터 실수를 로드 시점에 크게 알린다
                        ensureMsgf(Reward.ResourceType != EResourceType::Money, TEXT("DT_LiveOpsEvent %s: Money reward is forbidden"), *RowName.ToString());
                    }
                }
                for (const FLiveOpsHotTimeWindow& Window : Row->HotTime)
                {
                    // 규칙이 조용히 무시하기 전에 데이터 실수를 로드 시점에 크게 알린다
                    ensureMsgf(Window.StartHourKst >= 0 && Window.StartHourKst <= 23 && Window.EndHourKst >= 0 && Window.EndHourKst <= 23,
                        TEXT("DT_LiveOpsEvent %s: hot time hour out of [0, 23]"), *RowName.ToString());
                    ensureMsgf(Window.EndHourKst != Window.StartHourKst, TEXT("DT_LiveOpsEvent %s: hot time End == Start"), *RowName.ToString());
                    ensureMsgf(Window.Multiplier > 0.0f, TEXT("DT_LiveOpsEvent %s: hot time Multiplier must be > 0"), *RowName.ToString());
                }
                LiveOpsEvents.Add(*Row);
            }
        }
    }

    if (!LiveOpsNoticeDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_LiveOpsNotice 미로드 — 공지 기본값 없음"));
    }
    else
    {
        for (const FName RowName : LiveOpsNoticeDataTable->GetRowNames())
        {
            if (const FLiveOpsNoticeDef* Row = LiveOpsNoticeDataTable->FindRow<FLiveOpsNoticeDef>(RowName, TEXT("InitializeLiveOpsTables"), false))
            {
                ensureMsgf(!SeenNoticeIds.Contains(Row->Id), TEXT("DT_LiveOpsNotice %s: duplicate Id %s"), *RowName.ToString(), *Row->Id);
                SeenNoticeIds.Add(Row->Id);

                LiveOpsNotices.Add(*Row);
            }
        }
    }

    if (!LiveOpsMailDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_LiveOpsMail 미로드 — 글로벌 메일 기본값 없음"));
    }
    else
    {
        for (const FName RowName : LiveOpsMailDataTable->GetRowNames())
        {
            if (const FLiveOpsMailDef* Row = LiveOpsMailDataTable->FindRow<FLiveOpsMailDef>(RowName, TEXT("InitializeLiveOpsTables"), false))
            {
                ensureMsgf(!SeenMailIds.Contains(Row->Id), TEXT("DT_LiveOpsMail %s: duplicate Id %s"), *RowName.ToString(), *Row->Id);
                SeenMailIds.Add(Row->Id);

                for (const FMissionReward& Reward : Row->Rewards)
                {
                    // 보상에 Money 금지 (스펙 §0.5) — 데이터 실수를 로드 시점에 크게 알린다
                    ensureMsgf(Reward.ResourceType != EResourceType::Money, TEXT("DT_LiveOpsMail %s: Money reward is forbidden"), *RowName.ToString());
                }
                LiveOpsMails.Add(*Row);
            }
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManager] DT_LiveOpsEvent %d행 / DT_LiveOpsNotice %d행 / DT_LiveOpsMail %d행 로드"),
        LiveOpsEvents.Num(), LiveOpsNotices.Num(), LiveOpsMails.Num());
}

void UTableManagerSubsystem::InitializePanelIntroTable()
{
    PanelIntroMap.Empty();
    if (!PanelIntroDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_PanelIntro 미로드 — 패널 최초 진입 안내 없음"));
        return;
    }
    if (!TableManagerRowStructMatches<FPanelIntroTable>(PanelIntroDataTable, TEXT("DT_PanelIntro")))
    {
        return;
    }
    for (const auto& Pair : PanelIntroDataTable->GetRowMap())
    {
        const FPanelIntroTable* Row = reinterpret_cast<const FPanelIntroTable*>(Pair.Value);
        if (!Row || Row->PanelKey.IsNone())
        {
            continue;
        }
        PanelIntroMap.FindOrAdd(Row->PanelKey).Add(*Row);
    }
    // RowMap 순회 순서는 보장이 없다 — 재생 순서는 StepIndex 가 단독 권위
    for (auto& Pair : PanelIntroMap)
    {
        Pair.Value.Sort([](const FPanelIntroTable& A, const FPanelIntroTable& B)
        {
            return A.StepIndex < B.StepIndex;
        });
    }
}

void UTableManagerSubsystem::InitializeHelpTable()
{
    HelpMap.Empty();
    if (!HelpDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_Help 미로드 ― 도움말 팝오버 없음"));
        return;
    }
    if (!TableManagerRowStructMatches<FHelpTable>(HelpDataTable, TEXT("DT_Help")))
    {
        return;
    }
    for (const auto& Pair : HelpDataTable->GetRowMap())
    {
        const FHelpTable* Row = reinterpret_cast<const FHelpTable*>(Pair.Value);
        if (!Row || Row->HelpKey.IsNone())
        {
            continue;
        }
        HelpMap.Add(Row->HelpKey, *Row);
    }
    UE_LOG(LogTemp, Log, TEXT("[TableManager] DT_Help %d행 로드"), HelpMap.Num());
}

void UTableManagerSubsystem::InitializeCloudErrorTextTable()
{
    CloudErrorTextMap.Empty();
    if (!CloudErrorTextDataTable)
    {
        // 미로드면 모든 코드가 공통 폴백 문구로 떨어진다 ― 조용히 빈 안내가 뜨는 것보다 낫다
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_CloudErrorText 미로드 ― 서버 오류 안내가 공통 문구로만 표시됨"));
        return;
    }
    if (!TableManagerRowStructMatches<FCloudErrorTextTable>(CloudErrorTextDataTable, TEXT("DT_CloudErrorText")))
    {
        return;
    }
    for (const auto& Pair : CloudErrorTextDataTable->GetRowMap())
    {
        const FCloudErrorTextTable* Row = reinterpret_cast<const FCloudErrorTextTable*>(Pair.Value);
        if (!Row)
        {
            continue;
        }
        // Code 셀이 비면 RowName 을 코드로 본다 ― 행 이름 = 부록 A 코드가 임포트 규약이다
        const FName Code = Row->Code.IsNone() ? Pair.Key : Row->Code;
        if (Code.IsNone() || Row->Message.IsEmpty())
        {
            continue;
        }
        CloudErrorTextMap.Add(Code, Row->Message);
    }
    UE_LOG(LogTemp, Log, TEXT("[TableManager] DT_CloudErrorText %d행 로드"), CloudErrorTextMap.Num());
}

void UTableManagerSubsystem::InitializeLoadingTipTable()
{
    LoadingTipRows.Empty();
    if (!LoadingTipDataTable)
    {
        // 미로드면 전환 하단 밴드가 FLoadingTipRules::LastResort 한 줄로만 뜬다
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_LoadingTip 미로드 ― 전환 팁이 공통 문구로만 표시됨"));
        return;
    }
    if (!TableManagerRowStructMatches<FLoadingTipTable>(LoadingTipDataTable, TEXT("DT_LoadingTip")))
    {
        return;
    }
    for (const auto& Pair : LoadingTipDataTable->GetRowMap())
    {
        const FLoadingTipTable* Row = reinterpret_cast<const FLoadingTipTable*>(Pair.Value);
        if (!Row || Row->Body.IsEmpty())
        {
            continue;
        }
        FLoadingTipTable Entry = *Row;
        // TipKey 셀이 비면 RowName 을 키로 본다 ― 행 이름 = 키가 임포트 규약이다
        if (Entry.TipKey.IsNone())
        {
            Entry.TipKey = Pair.Key;
        }
        LoadingTipRows.Add(MoveTemp(Entry));
    }
    // GetRowMap 순회 순서는 보장되지 않는다 ― 가중 추첨이 재현 가능해야 하니 키로 정렬
    LoadingTipRows.Sort([](const FLoadingTipTable& A, const FLoadingTipTable& B)
        { return A.TipKey.LexicalLess(B.TipKey); });
    UE_LOG(LogTemp, Log, TEXT("[TableManager] DT_LoadingTip %d행 로드"), LoadingTipRows.Num());
}

bool UTableManagerSubsystem::GetGoalData(const FName& RowName, FGoalTable& OutData) const
{
    if (const FGoalTable* Found = GoalDataMap.Find(RowName))
    {
        OutData = *Found;
        return true;
    }
    return false;
}

// ========== Company Info ==========

void UTableManagerSubsystem::InitializeCompanyInfoTable()
{
    if (!CompanyInfoDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] CompanyInfoDataTable is NULL - DataTable may not exist yet"));
        return;
    }

    CompanyInfoTable.Empty();

    TArray<FName> RowNames = CompanyInfoDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FCompanyInfoTable* Row = CompanyInfoDataTable->FindRow<FCompanyInfoTable>(RowName, TEXT("InitializeCompanyInfoTable"));
        if (Row && Row->CompanyType != ECompanyType::None)
        {
            CompanyInfoTable.Add(Row->CompanyType, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] CompanyInfoTable Initialized (%d entries)"), CompanyInfoTable.Num());
}

FCompanyInfoTable UTableManagerSubsystem::GetCompanyInfo(ECompanyType CompanyType, bool& bOutSuccess) const
{
    if (const FCompanyInfoTable* Found = CompanyInfoTable.Find(CompanyType))
    {
        bOutSuccess = true;
        return *Found;
    }
    bOutSuccess = false;
    return FCompanyInfoTable();
}

// ========== Country Demand ==========

void UTableManagerSubsystem::InitializeCountryDemandTable()
{
    if (!CountryDemandDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] CountryDemandDataTable is NULL - DataTable may not exist yet"));
        return;
    }

    CountryDemandTable.Empty();

    TArray<FName> RowNames = CountryDemandDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FCountryDemandTable* Row = CountryDemandDataTable->FindRow<FCountryDemandTable>(RowName, TEXT("InitializeCountryDemandTable"));
        if (Row && Row->Country != ECountryType::None && Row->Industry != ECompanyType::None)
        {
            const FIntPoint Key(static_cast<int32>(Row->Country), static_cast<int32>(Row->Industry));
            CountryDemandTable.Add(Key, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] CountryDemandTable Initialized (%d entries)"), CountryDemandTable.Num());
}

FCountryDemandTable UTableManagerSubsystem::GetCountryDemand(ECountryType CountryType, ECompanyType Industry, bool& bOutSuccess) const
{
    const FIntPoint Key(static_cast<int32>(CountryType), static_cast<int32>(Industry));
    if (const FCountryDemandTable* Found = CountryDemandTable.Find(Key))
    {
        bOutSuccess = true;
        return *Found;
    }

    bOutSuccess = false;
    return FCountryDemandTable();
}

TArray<FCountryDemandTable> UTableManagerSubsystem::GetAllCountryDemands() const
{
    TArray<FCountryDemandTable> Out;
    Out.Reserve(CountryDemandTable.Num());
    for (const TPair<FIntPoint, FCountryDemandTable>& Pair : CountryDemandTable)
    {
        Out.Add(Pair.Value);
    }
    return Out;
}

// ========== Country MarketRole ==========

void UTableManagerSubsystem::InitializeCountryMarketRoleTable()
{
    if (!CountryMarketRoleDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] CountryMarketRoleDataTable is NULL - DataTable may not exist yet"));
        return;
    }

    CountryMarketRoleTable.Empty();

    TArray<FName> RowNames = CountryMarketRoleDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FCountryMarketRoleTable* Row = CountryMarketRoleDataTable->FindRow<FCountryMarketRoleTable>(RowName, TEXT("InitializeCountryMarketRoleTable"));
        if (Row && Row->Country != ECountryType::None && Row->Industry != ECompanyType::None)
        {
            const FIntPoint Key(static_cast<int32>(Row->Country), static_cast<int32>(Row->Industry));
            CountryMarketRoleTable.Add(Key, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] CountryMarketRoleTable Initialized (%d entries)"), CountryMarketRoleTable.Num());
}

FText UTableManagerSubsystem::GetMarketRole(ECountryType CountryType, ECompanyType Industry, bool& bOutSuccess) const
{
    const FIntPoint Key(static_cast<int32>(CountryType), static_cast<int32>(Industry));
    if (const FCountryMarketRoleTable* Found = CountryMarketRoleTable.Find(Key))
    {
        bOutSuccess = true;
        return Found->MarketRole;
    }

    bOutSuccess = false;
    return FText::GetEmpty();
}

// ========== HQ Level Table ==========

void UTableManagerSubsystem::InitializeHQLevelTable()
{
    if (!HQLevelDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] HQLevelDataTable is nullptr! DataTable may not exist yet."));
        return;
    }

    HQLevelTable.Empty();

    TArray<FName> RowNames = HQLevelDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FHQLevelData* Row = HQLevelDataTable->FindRow<FHQLevelData>(RowName, TEXT("InitializeHQLevelTable"));
        if (Row)
        {
            int32 Level = FCString::Atoi(*RowName.ToString());

            if (Level > 0)
            {
                HQLevelTable.Add(Level, *Row);
                UE_LOG(LogTemp, Log, TEXT("[TableManager] HQLevel Row '%s' -> Lv.%d: MoneyCost=%lld"),
                    *RowName.ToString(), Level, Row->MoneyCost);
            }
            else
            {
                UE_LOG(LogTemp, Warning, TEXT("[TableManager] HQLevel Row '%s' -> Invalid level (parsed as %d), SKIPPED"),
                    *RowName.ToString(), Level);
            }
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("[TableManager] HQLevel Row '%s' -> FindRow FAILED (wrong RowStruct?)"),
                *RowName.ToString());
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] HQLevel Table Initialized (%d entries)"), HQLevelTable.Num());
}

FHQLevelData UTableManagerSubsystem::GetHQLevelData(int32 Level, bool& bOutSuccess) const
{
    if (const FHQLevelData* Found = HQLevelTable.Find(Level))
    {
        bOutSuccess = true;
        return *Found;
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] HQLevelData not found for Level: %d"), Level);
    bOutSuccess = false;
    return FHQLevelData();
}

// ========== City Plot Table ==========

void UTableManagerSubsystem::InitializeCityPlotTable()
{
    if (!CityPlotDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] CityPlotDataTable is nullptr! DataTable may not exist yet."));
        return;
    }

    CityPlotMap.Empty();

    TArray<FName> RowNames = CityPlotDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FCityPlotData* Row = CityPlotDataTable->FindRow<FCityPlotData>(RowName, TEXT("InitializeCityPlotTable"));
        if (Row)
        {
            CityPlotMap.Add(RowName, *Row);
            UE_LOG(LogTemp, Log, TEXT("[TableManager] CityPlot Row '%s' -> Price=%lld, Capacity=%d, OwnedAtStart=%d"),
                *RowName.ToString(), Row->MoneyPrice, Row->BuildingCapacity, Row->bOwnedAtStart ? 1 : 0);
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("[TableManager] CityPlot Row '%s' -> FindRow FAILED (wrong RowStruct?)"),
                *RowName.ToString());
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] CityPlot Table Initialized (%d entries)"), CityPlotMap.Num());
}

FCityPlotData UTableManagerSubsystem::GetCityPlotData(FName PlotId, bool& bOk) const
{
    if (const FCityPlotData* Found = CityPlotMap.Find(PlotId))
    {
        bOk = true;
        return *Found;
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] CityPlotData not found for PlotId: %s"), *PlotId.ToString());
    bOk = false;
    return FCityPlotData();
}

void UTableManagerSubsystem::GetAllCityPlotRows(TArray<FName>& OutIds) const
{
    CityPlotMap.GetKeys(OutIds);
}

// ========== City Map Table ==========

void UTableManagerSubsystem::InitializeCityMapTables()
{
    CityMapPlotMap.Empty();

    if (!CityMapConfig)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] DA_CityMapConfig is nullptr! DataAsset may not exist yet."));
    }

    if (!CityMapPlotDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] CityMapPlotDataTable is nullptr! DataTable may not exist yet."));
        return;
    }

    for (const FName& RowName : CityMapPlotDataTable->GetRowNames())
    {
        if (const FCityMapPlotRow* Row = CityMapPlotDataTable->FindRow<FCityMapPlotRow>(RowName, TEXT("InitializeCityMapTables")))
        {
            CityMapPlotMap.Add(RowName, *Row);
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("[TableManager] CityMapPlot Row '%s' -> FindRow FAILED (wrong RowStruct?)"),
                *RowName.ToString());
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] CityMapPlot Table Initialized (%d entries)"), CityMapPlotMap.Num());
}

const FCityMapPlotRow* UTableManagerSubsystem::GetCityMapPlot(FName PlotId) const
{
    return CityMapPlotMap.Find(PlotId);
}

void UTableManagerSubsystem::GetAllCityMapPlotIds(TArray<FName>& Out) const
{
    CityMapPlotMap.GetKeys(Out);
    Out.Sort([this](const FName& A, const FName& B)
    {
        const int32 OrderA = CityMapPlotMap.FindChecked(A).SortOrder;
        const int32 OrderB = CityMapPlotMap.FindChecked(B).SortOrder;
        return OrderA != OrderB ? OrderA < OrderB : A.LexicalLess(B);
    });
}

const UCityMapConfig* UTableManagerSubsystem::GetCityMapConfig() const
{
    return CityMapConfig;
}

// ========== City Dressing Table ==========

void UTableManagerSubsystem::InitializeCityDressingTable()
{
    CityDressingMap.Empty();
    if (!CityDressingDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] CityDressingDataTable is nullptr"));
        return;
    }

    for (const FName& RowName : CityDressingDataTable->GetRowNames())
    {
        if (const FCityDressingData* Row = CityDressingDataTable->FindRow<FCityDressingData>(
            RowName, TEXT("InitializeCityDressingTable")))
        {
            CityDressingMap.Add(RowName, *Row);
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] Invalid CityDressing row: %s"),
                *RowName.ToString());
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] CityDressing Table Initialized (%d entries)"),
        CityDressingMap.Num());
}

void UTableManagerSubsystem::GetAllCityDressingRows(TArray<FCityDressingData>& OutRows) const
{
    CityDressingMap.GenerateValueArray(OutRows);
    OutRows.Sort([](const FCityDressingData& A, const FCityDressingData& B)
    {
        const int32 PresetCompare = A.PresetId.ToString().Compare(
            B.PresetId.ToString(), ESearchCase::CaseSensitive);
        if (PresetCompare != 0)
        {
            return PresetCompare < 0;
        }
        return A.SlotId.ToString().Compare(B.SlotId.ToString(), ESearchCase::CaseSensitive) < 0;
    });
}

// ========== City Company Table (도시 인수 — 스카이라인 가상회사) ==========

void UTableManagerSubsystem::InitializeCityCompanyTable()
{
    CityCompanyMap.Empty();
    if (!CityCompanyDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] CityCompanyDataTable is nullptr! (DT_CityCompany 미생성 — Task2 임포트 필요)"));
        return;
    }

    const TArray<FName> RowNames = CityCompanyDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FCityCompanyData* Row = CityCompanyDataTable->FindRow<FCityCompanyData>(RowName, TEXT("InitializeCityCompanyTable"));
        if (Row && Row->BuildingKey > 0)
        {
            CityCompanyMap.Add(Row->BuildingKey, *Row);
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("[TableManager] CityCompany Row '%s' -> 무효(BuildingKey<=0 또는 RowStruct 불일치)"), *RowName.ToString());
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] CityCompany Table Initialized (%d entries)"), CityCompanyMap.Num());
}

bool UTableManagerSubsystem::GetCityCompanyData(int32 BuildingKey, FCityCompanyData& OutData) const
{
    if (const FCityCompanyData* Found = CityCompanyMap.Find(BuildingKey))
    {
        OutData = *Found;
        return true;
    }
    return false;
}

bool UTableManagerSubsystem::GetCityCompanyIndustryLook(const FCityCompanyData& Company, FCityCompanyIndustryLook& OutLook) const
{
    if (!Company.IndustryLabelKR.IsEmpty())
    {
        OutLook.Name = FText::FromString(Company.IndustryLabelKR);
        OutLook.Accent = Company.BrandColor;
        OutLook.Glyph = Company.IndustryGlyph;
        return true;
    }
    bool bFound = false;
    const FCompanyInfoTable Info = GetCompanyInfo(Company.Industry, bFound);
    if (!bFound)
    {
        return false;
    }
    OutLook.Name = Info.DisplayName;
    OutLook.Accent = Info.AccentColor;
    OutLook.Glyph = Info.GlyphIcon;
    return true;
}

// ========== Menu Unlock Table ==========

void UTableManagerSubsystem::InitializeMenuUnlockTable()
{
    if (!MenuUnlockDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] MenuUnlockDataTable is nullptr! DataTable may not exist yet."));
        return;
    }

    MenuUnlockTable.Empty();

    TArray<FName> RowNames = MenuUnlockDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FMenuUnlockData* Row = MenuUnlockDataTable->FindRow<FMenuUnlockData>(RowName, TEXT("InitializeMenuUnlockTable"));
        if (Row)
        {
            MenuUnlockTable.Add(RowName, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] MenuUnlock Table Initialized (%d entries)"), MenuUnlockTable.Num());
}

FMenuUnlockData UTableManagerSubsystem::GetMenuUnlockData(FName ButtonName, bool& bOutSuccess) const
{
    if (const FMenuUnlockData* Found = MenuUnlockTable.Find(ButtonName))
    {
        bOutSuccess = true;
        return *Found;
    }

    bOutSuccess = false;
    return FMenuUnlockData();
}

FMenuUnlockData UTableManagerSubsystem::GetItemUnlockData(EItemType ItemType, bool& bOutFound) const
{
    const UEnum* ItemEnum = StaticEnum<EItemType>();
    const FMenuUnlockData* Unlock = ItemEnum
        ? MenuUnlockTable.Find(FName(*ItemEnum->GetNameStringByValue(static_cast<int64>(ItemType)))) : nullptr;
    bOutFound = Unlock != nullptr;
    return Unlock ? *Unlock : FMenuUnlockData();
}

bool UTableManagerSubsystem::IsItemUnlocked(EItemType ItemType) const
{
    bool bRowFound = false;
    const FMenuUnlockData Unlock = GetItemUnlockData(ItemType, bRowFound);
    if (!bRowFound && ItemUnlockRules::RequiresUnlockRow(ItemType) && !MissingUnlockRowWarned.Contains(ItemType))
    {
        MissingUnlockRowWarned.Add(ItemType);
        const UEnum* ItemEnum = StaticEnum<EItemType>();
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] DT_MenuUnlock 에 %s 해금 행이 없어 잠가 둔다 (재임포트 확인)"),
            ItemEnum ? *ItemEnum->GetNameStringByValue(static_cast<int64>(ItemType)) : TEXT("?"));
    }
    int32 HQLevel = 0;
    if (bRowFound && Unlock.RequiredHQLevel > 0)
    {
        USaveLoadManager* SaveMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<USaveLoadManager>() : nullptr;
        if (!SaveMgr)
        {
            return false;
        }
        HQLevel = SaveMgr->GetHQLevel();
    }
    return ItemUnlockRules::IsUnlocked(ItemType, bRowFound, Unlock.RequiredHQLevel, HQLevel);
}

bool UTableManagerSubsystem::IsShopRowUnlocked(const FShopItemTable& Row) const
{
    if (!IsItemUnlocked(Row.Item))
    {
        return false;
    }
    if (!Row.IsBundle())
    {
        return true;
    }
    for (const FShopBundleEntry& Grant : Row.BundleItems)
    {
        if (Grant.Item != EItemType::None && !IsItemUnlocked(Grant.Item))
        {
            return false;
        }
    }
    return true;
}

// ========== Profile Image Table ==========

void UTableManagerSubsystem::InitializeProfileImageTable()
{
    if (!ProfileImageDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] ProfileImageDataTable is nullptr! DataTable may not exist yet."));
        return;
    }

    ProfileImageTable.Empty();

    TArray<FName> RowNames = ProfileImageDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FProfileImageData* Row = ProfileImageDataTable->FindRow<FProfileImageData>(RowName, TEXT("InitializeProfileImageTable"));
        if (Row)
        {
            ProfileImageTable.Add(Row->ImageID, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] ProfileImage Table Initialized (%d entries)"), ProfileImageTable.Num());
}

FProfileImageData UTableManagerSubsystem::GetProfileImageData(int32 ImageID, bool& bOutSuccess) const
{
    if (const FProfileImageData* Found = ProfileImageTable.Find(ImageID))
    {
        bOutSuccess = true;
        return *Found;
    }

    bOutSuccess = false;
    return FProfileImageData();
}

TArray<FProfileImageData> UTableManagerSubsystem::GetAllProfileImages() const
{
    TArray<FProfileImageData> Result;
    ProfileImageTable.GenerateValueArray(Result);
    // ImageID 순으로 정렬
    Result.Sort([](const FProfileImageData& A, const FProfileImageData& B) { return A.ImageID < B.ImageID; });
    return Result;
}

// ========== Product Recipe Tables ==========

void UTableManagerSubsystem::InitializeRecipeTable_Electronics()
{
    if (!RecipeDataTable_Electronics)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] RecipeDataTable_Electronics is NULL - DataTable may not exist yet"));
        return;
    }

    RecipeTable_Electronics.Empty();
    TArray<FName> RowNames = RecipeDataTable_Electronics->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FProductRecipeTable* Row = RecipeDataTable_Electronics->FindRow<FProductRecipeTable>(RowName, TEXT("InitializeRecipeTable_Electronics"));
        if (Row)
        {
            RecipeTable_Electronics.Add(Row->ProjectIndex, *Row);
        }
    }
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] RecipeTable_Electronics Initialized (%d entries)"), RecipeTable_Electronics.Num());
}

void UTableManagerSubsystem::InitializeRecipeTable_Automobile()
{
    if (!RecipeDataTable_Automobile)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] RecipeDataTable_Automobile is NULL - DataTable may not exist yet"));
        return;
    }

    RecipeTable_Automobile.Empty();
    TArray<FName> RowNames = RecipeDataTable_Automobile->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FProductRecipeTable* Row = RecipeDataTable_Automobile->FindRow<FProductRecipeTable>(RowName, TEXT("InitializeRecipeTable_Automobile"));
        if (Row)
        {
            RecipeTable_Automobile.Add(Row->ProjectIndex, *Row);
        }
    }
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] RecipeTable_Automobile Initialized (%d entries)"), RecipeTable_Automobile.Num());
}

void UTableManagerSubsystem::InitializeRecipeTable_Semiconductor()
{
    if (!RecipeDataTable_Semiconductor)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] RecipeDataTable_Semiconductor is NULL - DataTable may not exist yet"));
        return;
    }

    RecipeTable_Semiconductor.Empty();
    TArray<FName> RowNames = RecipeDataTable_Semiconductor->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FProductRecipeTable* Row = RecipeDataTable_Semiconductor->FindRow<FProductRecipeTable>(RowName, TEXT("InitializeRecipeTable_Semiconductor"));
        if (Row)
        {
            RecipeTable_Semiconductor.Add(Row->ProjectIndex, *Row);
        }
    }
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] RecipeTable_Semiconductor Initialized (%d entries)"), RecipeTable_Semiconductor.Num());
}

FProductRecipeTable UTableManagerSubsystem::GetProductRecipe(ECompanyType CompanyType, int32 ProjectIndex, bool& bOutSuccess) const
{
    const TMap<int32, FProductRecipeTable>* TargetTable = nullptr;
    switch (CompanyType)
    {
    case ECompanyType::Electronics: TargetTable = &RecipeTable_Electronics; break;
    case ECompanyType::Automobile:     TargetTable = &RecipeTable_Automobile;     break;
    case ECompanyType::Semiconductor:  TargetTable = &RecipeTable_Semiconductor;  break;
    default:
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] GetProductRecipe: Invalid CompanyType %d"), static_cast<int32>(CompanyType));
        bOutSuccess = false;
        return FProductRecipeTable();
    }

    if (const FProductRecipeTable* Found = TargetTable->Find(ProjectIndex))
    {
        bOutSuccess = true;
        return *Found;
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] GetProductRecipe: Recipe not found for %s Index %d"),
        *CompanyTypeToString(CompanyType), ProjectIndex);
    bOutSuccess = false;
    return FProductRecipeTable();
}

void UTableManagerSubsystem::InitializeDepartmentDisplayTable()
{
    if (!DepartmentDisplayDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] DepartmentDisplayDataTable is NULL - falling back to game default DepartmentToString"));
        return;
    }

    DepartmentDisplayMap.Empty();

    TArray<FName> RowNames = DepartmentDisplayDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FDepartmentDisplayRow* Row = DepartmentDisplayDataTable->FindRow<FDepartmentDisplayRow>(RowName, TEXT("InitializeDepartmentDisplayTable"));
        if (Row)
        {
            FIntPoint Key = FDepartmentDisplayRow::MakeKey(Row->CompanyType, Row->Department);
            DepartmentDisplayMap.Add(Key, Row->DisplayName);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] DepartmentDisplay Table Initialized (%d entries)"), DepartmentDisplayMap.Num());
}

FText UTableManagerSubsystem::GetDepartmentDisplayName(ECompanyType CompanyType, EEmployeeDepartment Department) const
{
    // 폴백 1: 회사 컨텍스트 없거나 매핑 데이터 없으면 게임 기본값
    if (CompanyType != ECompanyType::None && DepartmentDisplayMap.Num() > 0)
    {
        const FIntPoint Key = FDepartmentDisplayRow::MakeKey(CompanyType, Department);
        if (const FText* Found = DepartmentDisplayMap.Find(Key))
        {
            return *Found;
        }
    }

    // 폴백 2: 기본 한글명 (게임 기준 = 개발팀, 기획팀, 영업팀, ...)
    return FText::FromString(DepartmentToString(Department));
}

// ========== Quality Grade Display Table ==========

void UTableManagerSubsystem::InitializeQualityGradeDisplayTable()
{
    QualityGradeDisplayMap.Empty();

    if (!QualityGradeDisplayDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] QualityGradeDisplayDataTable is NULL — DT_QualityGradeDisplay 자산 누락 또는 경로 불일치. 산업별 품질 등급 라벨 빈 FText 반환."));
        return;
    }

    for (const FName& RowName : QualityGradeDisplayDataTable->GetRowNames())
    {
        const FQualityGradeDisplayRow* Row = QualityGradeDisplayDataTable->FindRow<FQualityGradeDisplayRow>(RowName, TEXT("InitializeQualityGradeDisplayTable"));
        if (!Row) continue;

        const FIntPoint Key = FQualityGradeDisplayRow::MakeKey(Row->CompanyType, Row->Grade);
        QualityGradeDisplayMap.Add(Key, *Row);
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] QualityGradeDisplay Table Initialized (%d entries)"), QualityGradeDisplayMap.Num());
}

FText UTableManagerSubsystem::GetQualityGradeLabel(ECompanyType CompanyType, EQualityGrade Grade) const
{
    if (CompanyType == ECompanyType::None) return FText::GetEmpty();

    const FIntPoint Key = FQualityGradeDisplayRow::MakeKey(CompanyType, Grade);
    if (const FQualityGradeDisplayRow* Found = QualityGradeDisplayMap.Find(Key))
    {
        return Found->DisplayName;
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] QualityGradeLabel 미매핑: Company=%d, Grade=%d — DT_QualityGradeDisplay row 누락"),
        static_cast<int32>(CompanyType), static_cast<int32>(Grade));
    return FText::GetEmpty();
}

bool UTableManagerSubsystem::GetCompanyFeatureUnlock(FName FeatureKey, FCompanyFeatureUnlockTable& OutData) const
{
    OutData = FCompanyFeatureUnlockTable();
    if (const FCompanyFeatureUnlockTable* Found = CompanyFeatureUnlockMap.Find(FeatureKey))
    {
        if (Found->RequiredCompanyLevel > 0)
        {
            OutData = *Found;
            return true;
        }
    }
    UE_LOG(LogTemp, Warning, TEXT("[TableManager] Missing or invalid company feature unlock row: %s"), *FeatureKey.ToString());
    return false;
}

bool UTableManagerSubsystem::GetQualityGradeDisplayData(ECompanyType CompanyType, EQualityGrade Grade, FQualityGradeDisplayRow& OutData) const
{
    OutData = FQualityGradeDisplayRow();
    const FIntPoint Key = FQualityGradeDisplayRow::MakeKey(CompanyType, Grade);
    if (const FQualityGradeDisplayRow* Found = QualityGradeDisplayMap.Find(Key))
    {
        OutData = *Found;
        return true;
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] QualityGradeDisplay 미매핑: Company=%d, Grade=%d — DT_QualityGradeDisplay row 누락"),
        static_cast<int32>(CompanyType), static_cast<int32>(Grade));
    return false;
}

// ========== Employee Potential / Additional Option Display ==========

void UTableManagerSubsystem::InitializeEmployeePotentialDisplayTables()
{
    PotentialOptionDisplayMap.Empty();
    AdditionalOptionDisplayMap.Empty();

    if (PotentialOptionDisplayDataTable)
    {
        for (const FName& RowName : PotentialOptionDisplayDataTable->GetRowNames())
        {
            const FPotentialOptionDisplayRow* Row = PotentialOptionDisplayDataTable->FindRow<FPotentialOptionDisplayRow>(RowName, TEXT("InitializeEmployeePotentialDisplayTables"));
            if (!Row) continue;
            PotentialOptionDisplayMap.Add(Row->OptionType, Row->DisplayName);
        }
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] PotentialOptionDisplayDataTable is NULL — DT_EmployeePotentialDisplay 자산 누락"));
    }

    if (AdditionalOptionDisplayDataTable)
    {
        for (const FName& RowName : AdditionalOptionDisplayDataTable->GetRowNames())
        {
            const FAdditionalOptionDisplayRow* Row = AdditionalOptionDisplayDataTable->FindRow<FAdditionalOptionDisplayRow>(RowName, TEXT("InitializeEmployeePotentialDisplayTables"));
            if (!Row) continue;
            AdditionalOptionDisplayMap.Add(Row->OptionType, Row->DisplayName);
        }
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] AdditionalOptionDisplayDataTable is NULL — DT_EmployeeAdditionalDisplay 자산 누락"));
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] EmployeePotentialDisplay Tables Initialized (Potential=%d, Additional=%d entries)"),
        PotentialOptionDisplayMap.Num(), AdditionalOptionDisplayMap.Num());
}

FText UTableManagerSubsystem::GetPotentialOptionDisplayName(EPotentialOptionType OptionType) const
{
    if (const FText* Found = PotentialOptionDisplayMap.Find(OptionType))
    {
        return *Found;
    }
    return FText::GetEmpty();
}

FText UTableManagerSubsystem::GetAdditionalOptionDisplayName(EAdditionalOptionType OptionType) const
{
    if (const FText* Found = AdditionalOptionDisplayMap.Find(OptionType))
    {
        return *Found;
    }
    return FText::GetEmpty();
}

// ========== Trade Order Tier Display ==========

void UTableManagerSubsystem::InitializeTradeOrderTierDisplayTable()
{
    TradeOrderTierDisplayMap.Empty();
    if (!TradeOrderTierDisplayDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] TradeOrderTierDisplayDataTable is NULL — DT_TradeOrderTierDisplay 자산 누락"));
        return;
    }

    for (const FName& RowName : TradeOrderTierDisplayDataTable->GetRowNames())
    {
        const FTradeOrderTierDisplayRow* Row = TradeOrderTierDisplayDataTable->FindRow<FTradeOrderTierDisplayRow>(RowName, TEXT("InitializeTradeOrderTierDisplayTable"));
        if (!Row) continue;
        TradeOrderTierDisplayMap.Add(Row->Tier, *Row);
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] TradeOrderTierDisplay Table Initialized (%d entries)"), TradeOrderTierDisplayMap.Num());
}

bool UTableManagerSubsystem::GetTradeOrderTierDisplay(ETradeOrderTier Tier, FText& OutLabel, FLinearColor& OutColor) const
{
    if (const FTradeOrderTierDisplayRow* Found = TradeOrderTierDisplayMap.Find(Tier))
    {
        OutLabel = Found->Label;
        OutColor = Found->Color;
        return true;
    }
    return false;
}

// ========== Step Display Name Table ==========

namespace
{
    // ECompanyType → CSV / RowName 표준 문자열 (enum 이름과 동일)
    static FString CompanyTypeToRowToken(ECompanyType InType)
    {
        switch (InType)
        {
        case ECompanyType::Game:           return TEXT("Game");
        case ECompanyType::Electronics: return TEXT("Electronics");
        case ECompanyType::Finance:        return TEXT("Finance");
        case ECompanyType::IT:             return TEXT("IT");
        case ECompanyType::Semiconductor:  return TEXT("Semiconductor");
        case ECompanyType::Automobile:     return TEXT("Automobile");
        default:                           return FString();
        }
    }
}

void UTableManagerSubsystem::InitializeStepDisplayNameTable()
{
    if (!StepDisplayNameDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] StepDisplayNameDataTable is NULL - Step 이름 lookup은 빈 FText 반환"));
        return;
    }

    StepDisplayNameMap.Empty();

    TArray<FName> RowNames = StepDisplayNameDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FStepDisplayNameRow* Row = StepDisplayNameDataTable->FindRow<FStepDisplayNameRow>(RowName, TEXT("InitializeStepDisplayNameTable"));
        if (Row)
        {
            StepDisplayNameMap.Add(RowName, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] StepDisplayName Table Initialized (%d entries)"), StepDisplayNameMap.Num());
}

void UTableManagerSubsystem::InitializeDisciplineDisplayTable()
{
    if (!DisciplineDisplayDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] DisciplineDisplayDataTable is NULL - 직능 표시명은 빈 FText 반환"));
        return;
    }
    DisciplineDisplayMap.Empty();
    for (const FName& RowName : DisciplineDisplayDataTable->GetRowNames())
    {
        if (const FDisciplineDisplayRow* Row = DisciplineDisplayDataTable->FindRow<FDisciplineDisplayRow>(RowName, TEXT("InitializeDisciplineDisplayTable")))
        {
            const ECompanyType Company = StringToCompanyType(Row->CompanyType);
            // None 은 "미인식"과 "미배치(산업 없음)" 둘 다의 값이다 — 문자열이 명시적으로 "None" 인 행은
            // 사무실 진입처럼 산업이 없는 맥락의 표시명이라 등록하고, 그 외 미인식만 스킵한다
            if (Company == ECompanyType::None && !Row->CompanyType.Equals(TEXT("None"), ESearchCase::IgnoreCase))
            {
                UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] DisciplineDisplay row '%s' CompanyType '%s' 미인식 - 스킵"), *RowName.ToString(), *Row->CompanyType);
                continue;
            }
            DisciplineDisplayMap.Add(Company, *Row);
        }
    }
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] DisciplineDisplay Table Initialized (%d entries)"), DisciplineDisplayMap.Num());
}

FText UTableManagerSubsystem::GetDisciplineDisplayName(ECompanyType CompanyType, int32 SlotIndex) const
{
    if (const FDisciplineDisplayRow* Row = DisciplineDisplayMap.Find(CompanyType))
    {
        switch (SlotIndex)
        {
        case 0: return Row->Plan;
        case 1: return Row->Dev;
        case 2: return Row->Graphics;
        case 3: return Row->Sound;
        case 4: return Row->Server;
        case 5: return Row->QA;
        default: break;
        }
    }
    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] DisciplineDisplay 매핑 없음: Company=%d Slot=%d"), static_cast<int32>(CompanyType), SlotIndex);
    return FText::GetEmpty();
}

void UTableManagerSubsystem::InitializeUIVFXTexTable()
{
    if (!UIVFXTexDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] UIVFXTexDataTable is NULL - VFX 텍스처 주입은 조용히 생략됨"));
        return;
    }

    UIVFXTexMap.Empty();

    TArray<FName> RowNames = UIVFXTexDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        if (FUIVFXTexRow* Row = UIVFXTexDataTable->FindRow<FUIVFXTexRow>(RowName, TEXT("InitializeUIVFXTexTable")))
        {
            UIVFXTexMap.Add(RowName, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] UIVFXTex Table Initialized (%d entries)"), UIVFXTexMap.Num());
}

bool UTableManagerSubsystem::GetUIVFXTexRow(FName Key, FUIVFXTexRow& OutRow) const
{
    // 디자이너는 GameInstance 캐시가 없다. 같은 생성자 로드 DT를 읽어 재임포트도 프리뷰에 반영한다.
    const FUIVFXTexRow* Found = HasAnyFlags(RF_ClassDefaultObject)
        ? (UIVFXTexDataTable ? UIVFXTexDataTable->FindRow<FUIVFXTexRow>(Key, TEXT("GetUIVFXTexRow"), false) : nullptr)
        : UIVFXTexMap.Find(Key);
    if (Found)
    {
        OutRow = *Found;
        return true;
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] UIVFXTex row not found: %s"), *Key.ToString());
    return false;
}

const FTrainingTopicRow* UTableManagerSubsystem::FindTrainingTopic(ECompanyType Company, int32 Course, int32& OutLevel) const
{
    OutLevel = 0;
    const TArray<FTrainingTopicRow>* Topics = TrainingTopicsByCompany.Find(Company);
    if (Course < 1 || !Topics || Topics->IsEmpty())
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] Training topic missing for company %d, course %d"), static_cast<int32>(Company), Course);
        return nullptr;
    }

    const int32 TopicCount = Topics->Num();
    OutLevel = (Course - 1) / TopicCount + 1;
    return &(*Topics)[(Course - 1) % TopicCount];
}

void UTableManagerSubsystem::InitializePanelThemeTable()
{
    PanelThemeMap.Empty();
    if (!PanelThemeDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] DT_PanelTheme is missing"));
        return;
    }

    for (const FName& RowName : PanelThemeDataTable->GetRowNames())
    {
        if (const FPanelThemeRow* Row = PanelThemeDataTable->FindRow<FPanelThemeRow>(RowName, TEXT("InitializePanelThemeTable")))
        {
            PanelThemeMap.Add(RowName, *Row);
        }
    }
}

bool UTableManagerSubsystem::GetPanelThemeRow(FName Key, FPanelThemeRow& OutRow) const
{
    OutRow = FPanelThemeRow();
    if (Key.IsNone()) { return false; }

    const FPanelThemeRow* Found = HasAnyFlags(RF_ClassDefaultObject)
        ? (PanelThemeDataTable ? PanelThemeDataTable->FindRow<FPanelThemeRow>(Key, TEXT("GetPanelThemeRow"), false) : nullptr)
        : PanelThemeMap.Find(Key);
    if (Found)
    {
        OutRow = *Found;
        return true;
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] PanelTheme row not found: %s"), *Key.ToString());
    return false;
}

void UTableManagerSubsystem::InitializeShopItemTable()
{
    if (!ShopItemDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] ShopItemDataTable is NULL - 상점 그리드는 빈 상태로 표시됨"));
        return;
    }

    ShopItemMap.Empty();

    TArray<FName> RowNames = ShopItemDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        if (FShopItemTable* Row = ShopItemDataTable->FindRow<FShopItemTable>(RowName, TEXT("InitializeShopItemTable")))
        {
            ShopItemMap.Add(RowName, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] ShopItem Table Initialized (%d entries)"), ShopItemMap.Num());
}

void UTableManagerSubsystem::InitializeLaunchLootTable()
{
    if (!LaunchLootDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] LaunchLootDataTable is NULL - 출시 전리품 드랍은 빈 상태"));
        return;
    }

    LaunchLootMap.Empty();

    int32 EntryCount = 0;
    TArray<FName> RowNames = LaunchLootDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        if (FLaunchLootTable* Row = LaunchLootDataTable->FindRow<FLaunchLootTable>(RowName, TEXT("InitializeLaunchLootTable")))
        {
            // ReviewScoreToTableKey 가 Low/Mid/High 만 만들어내므로 그 밖의 키는 아무도 조회 못 하는 유령 그룹 = CSV 오타
            // (넣기는 한다 — 치트 LootRoll 로 임의 키를 조회할 수 있어야 오타 그룹을 눈으로 확인할 수 있다)
            if (Row->TableKey != FName(TEXT("Low")) && Row->TableKey != FName(TEXT("Mid")) && Row->TableKey != FName(TEXT("High")))
            {
                UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] LaunchLoot row '%s' TableKey '%s' 는 Low/Mid/High 밖 - 출시 롤이 절대 조회하지 않는다(CSV 오타 의심)"),
                    *RowName.ToString(), *Row->TableKey.ToString());
            }
            // 재화·아이템 배타 계약 — 둘 다 채우면 RollLoot 의 저장 분기가 재화만 채워, 병합 술어가 매 롤 새 카드를 만든다
            if (Row->ResourceType != EResourceType::None && Row->ItemType != EItemType::None)
            {
                UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] LaunchLoot row '%s' 가 ResourceType 과 ItemType 을 동시 지정 - 아이템이 무시된다(둘 중 하나만 채울 것)"),
                    *RowName.ToString());
            }
            if (Row->AmountMin < 1 || Row->AmountMax < Row->AmountMin)
            {
                UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] LaunchLoot row '%s' 지급량 범위 이상 (Min=%lld Max=%lld) - 0/음수는 UI 카드까지 새어나간다"),
                    *RowName.ToString(), Row->AmountMin, Row->AmountMax);
                continue;   // 롤 풀에 넣으면 RandRange(Min>Max) 와 0/음수 지급이 그대로 나간다(출석·워크스테이션 선례와 동일 처리)
            }

            LaunchLootMap.FindOrAdd(Row->TableKey).Add(*Row);
            ++EntryCount;
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] LaunchLoot Table Initialized (%d tables / %d entries)"), LaunchLootMap.Num(), EntryCount);
}

const TArray<FLaunchLootTable>* UTableManagerSubsystem::GetLaunchLootEntries(FName TableKey) const
{
    return LaunchLootMap.Find(TableKey);
}

bool UTableManagerSubsystem::GetShopItemRow(FName RowName, FShopItemTable& OutRow) const
{
    if (const FShopItemTable* Found = FindShopItemRow(RowName))
    {
        OutRow = *Found;
        return true;
    }
    return false;
}

const FShopItemTable* UTableManagerSubsystem::FindShopItemRow(FName RowName) const
{
    if (const FShopItemTable* Found = ShopItemMap.Find(RowName))
    {
        return Found;
    }

    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] ShopItem row not found: %s"), *RowName.ToString());
    return nullptr;
}

UTexture2D* UTableManagerSubsystem::GetItemIcon(EItemType ItemType, bool& bOutFound) const
{
    bOutFound = false;
    if (ItemType == EItemType::AccelerationTicket)
    {
        FAccelerationTicketTable Ticket;
        UTexture2D* Icon = GetAccelerationTicket(Ticket) ? Ticket.Icon.LoadSynchronous() : nullptr;
        bOutFound = Icon != nullptr;
        return Icon;
    }
    if (ItemType == EItemType::None)
    {
        return nullptr;
    }
    // 한 EItemType 의 아이콘은 어느 상점 행이든 동일 가정 — 첫 매치 반환
    for (const TPair<FName, FShopItemTable>& Pair : ShopItemMap)
    {
        if (Pair.Value.Item == ItemType && !Pair.Value.Icon.IsNull())
        {
            bOutFound = true;
            return Pair.Value.Icon.LoadSynchronous();
        }
    }
    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] GetItemIcon: DT_ShopItem 에 아이콘 없음 (ItemType=%d)"), (int32)ItemType);
    return nullptr;
}

UObject* UTableManagerSubsystem::GetItemIconResource(EItemType ItemType, bool& bOutFound) const
{
    bOutFound = false;
    if (ItemType == EItemType::AccelerationTicket) return GetItemIcon(ItemType, bOutFound);
    if (ItemType == EItemType::None)
    {
        return nullptr;
    }
    for (const TPair<FName, FShopItemTable>& Pair : ShopItemMap)
    {
        if (Pair.Value.Item != ItemType) { continue; }
        if (UObject* Resource = Pair.Value.ResolveIconResource())
        {
            bOutFound = true;
            return Resource;
        }
    }
    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] GetItemIconResource: DT_ShopItem 에 아이콘 없음 (ItemType=%d)"), (int32)ItemType);
    return nullptr;
}

bool UTableManagerSubsystem::GetShopItemByItemType(EItemType ItemType, FShopItemTable& OutRow) const
{
    if (ItemType == EItemType::None)
    {
        return false;
    }
    // 한 EItemType 의 표시정보는 어느 상점 행이든 동일 가정 — 첫 매치 반환 (GetItemIcon 과 동일 정책)
    for (const TPair<FName, FShopItemTable>& Pair : ShopItemMap)
    {
        if (Pair.Value.Item == ItemType)
        {
            OutRow = Pair.Value;
            return true;
        }
    }
    // Loud failure: DT 행 누락(미임포트 등)을 즉시 드러냄 (GetItemIcon 과 동일 정책)
    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] GetShopItemByItemType: DT_ShopItem 에 행 없음 (ItemType=%d)"), (int32)ItemType);
    return false;
}

TArray<FName> UTableManagerSubsystem::GetAllShopItemRowsForTab(EShopTab Tab) const
{
    TArray<FName> Names;
    for (const TPair<FName, FShopItemTable>& Pair : ShopItemMap)
    {
        if (Pair.Value.Tab == Tab)
        {
            Names.Add(Pair.Key);
        }
    }
    return Names;
}

TArray<FName> UTableManagerSubsystem::GetShopItemRowsForTab(EShopTab Tab) const
{
    TArray<TPair<FName, int32>> Found;
    for (const TPair<FName, FShopItemTable>& Pair : ShopItemMap)
    {
        // 아직 해금되지 않은 아이템을 파는 행(묶음 구성품 포함)은 진열하지 않는다 ― 구매 재확인과 같은 판정
        if (Pair.Value.Tab == Tab && IsShopRowUnlocked(Pair.Value))
        {
            Found.Emplace(Pair.Key, Pair.Value.SortOrder);
        }
    }
    Found.Sort([](const TPair<FName, int32>& A, const TPair<FName, int32>& B) { return A.Value < B.Value; });

    TArray<FName> Names;
    Names.Reserve(Found.Num());
    for (const TPair<FName, int32>& P : Found)
    {
        Names.Add(P.Key);
    }
    return Names;
}

bool UTableManagerSubsystem::ApplyUIVFXTexture(FName Key, UImage* Image) const
{
    if (!Image)
    {
        return false;
    }

    FUIVFXTexRow Row;
    if (!GetUIVFXTexRow(Key, Row) || Row.Texture.IsNull())
    {
        return false;
    }

    UTexture2D* Tex = Row.Texture.LoadSynchronous();
    if (!Tex)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] UIVFXTex texture load failed: %s"), *Key.ToString());
        return false;
    }

    FSlateBrush Brush;
    Brush.SetResourceObject(Tex);
    Brush.ImageSize = Row.ImageSize;
    Brush.TintColor = FSlateColor(Row.Tint);
    Image->SetBrush(Brush);
    return true;
}

void UTableManagerSubsystem::InitializeEventChoiceIconTable()
{
    EventChoiceIconMap.Empty();
    if (!EventChoiceIconDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] EventChoiceIconDataTable is NULL — DT_EventChoiceIcon 자산 누락 (이벤트 카드 아이콘 미표시)"));
        return;
    }

    for (const FName& RowName : EventChoiceIconDataTable->GetRowNames())
    {
        const FEventChoiceIconRow* Row = EventChoiceIconDataTable->FindRow<FEventChoiceIconRow>(RowName, TEXT("InitializeEventChoiceIconTable"));
        if (Row && Row->Archetype != EChoiceArchetype::None)
        {
            EventChoiceIconMap.Add(Row->Archetype, Row->Icon);
        }
    }
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] EventChoiceIcon Table Initialized (%d entries)"), EventChoiceIconMap.Num());
}

UTexture2D* UTableManagerSubsystem::GetEventChoiceIcon(EChoiceArchetype Archetype) const
{
    if (Archetype == EChoiceArchetype::None)
    {
        return nullptr;
    }

    const TSoftObjectPtr<UTexture2D>* Found = EventChoiceIconMap.Find(Archetype);
    if (!Found || Found->IsNull())
    {
        // 아키타입이 있는데 행·아이콘이 없으면 카드 아이콘이 조용히 숨는다 — DT 누락을 드러낸다
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] GetEventChoiceIcon: DT_EventChoiceIcon 에 아이콘 없음 (Archetype=%s)"),
            *UEnum::GetValueAsString(Archetype));
        return nullptr;
    }
    return Found->LoadSynchronous();
}

FText UTableManagerSubsystem::GetStepDisplayName(ECompanyType CompanyType, FName VariantKey, int32 StepNumber) const
{
    const FString CompanyToken = CompanyTypeToRowToken(CompanyType);

    if (StepDisplayNameMap.Num() > 0 && !CompanyToken.IsEmpty())
    {
        // 1) {CompanyType}_{Variant} 우선 lookup
        // composite row의 Step 이름이 빈값이면 → 단독 row 폴백 (variant가 해당 Step 미지정)
        if (!VariantKey.IsNone())
        {
            const FName CompositeKey(*FString::Printf(TEXT("%s_%s"), *CompanyToken, *VariantKey.ToString()));
            if (const FStepDisplayNameRow* Found = StepDisplayNameMap.Find(CompositeKey))
            {
                FText Name = Found->GetStepName(StepNumber);
                if (!Name.IsEmpty())
                {
                    return Name;
                }
            }
        }

        // 2) {CompanyType} 단독 lookup — row를 찾으면 결과 확정 (빈값도 존중, 코드 폴백 금지)
        // DT에서 의도적으로 비워둔 Step은 "이 산업은 이 Step이 없음"을 의미 → UI Collapsed 처리됨
        const FName CompanyOnlyKey(*CompanyToken);
        if (const FStepDisplayNameRow* Found = StepDisplayNameMap.Find(CompanyOnlyKey))
        {
            return Found->GetStepName(StepNumber);
        }

        UE_LOG(LogTemp, Warning, TEXT("[StepDisplay] 매핑 없음: Company=%s, Variant=%s, Step=%d, MapSize=%d - DT_StepDisplayName 확인 필요"),
            *CompanyToken, *VariantKey.ToString(), StepNumber, StepDisplayNameMap.Num());
    }
    else if (StepDisplayNameMap.Num() == 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("[StepDisplay] StepDisplayNameMap is EMPTY - DT_StepDisplayName 재 import 필요"));
    }

    // DT가 단일 진실 소스. 매핑 없으면 빈 FText 반환 → UI가 Collapsed 처리 (loud failure 의도)
    return FText::GetEmpty();
}

// ===== Building Enhancement Definition =====

void UTableManagerSubsystem::InitializeBuildingEnhancementDefinitionTable()
{
    if (!BuildingEnhancementDefinitionDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] BuildingEnhancementDefinitionDataTable is NULL - 강화 슬롯 패널 비어 보일 수 있음"));
        return;
    }

    EnhancementDefinitionTable.Empty();

    TArray<FName> RowNames = BuildingEnhancementDefinitionDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FBuildingEnhancementDefinition* Row = BuildingEnhancementDefinitionDataTable->FindRow<FBuildingEnhancementDefinition>(
            RowName, TEXT("InitializeBuildingEnhancementDefinitionTable"));
        if (Row)
        {
            // Key는 EnhancementType으로 통일 (RowName은 식별자, 키는 enum) — 중복 enum 있으면 뒤 행이 덮어씀
            EnhancementDefinitionTable.Add(Row->EnhancementType, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] BuildingEnhancementDefinition Table Initialized (%d entries)"),
        EnhancementDefinitionTable.Num());
}

bool UTableManagerSubsystem::GetEnhancementDefinition(EBuildingEnhancementType Type, FBuildingEnhancementDefinition& OutDef) const
{
    if (const FBuildingEnhancementDefinition* Found = EnhancementDefinitionTable.Find(Type))
    {
        OutDef = *Found;
        return true;
    }
    return false;
}


TArray<FBuildingEnhancementDefinition> UTableManagerSubsystem::GetEnhancementsForCompanyType(ECompanyType CompanyType) const
{
    TArray<FBuildingEnhancementDefinition> Result;

    for (const TPair<EBuildingEnhancementType, FBuildingEnhancementDefinition>& Pair : EnhancementDefinitionTable)
    {
        const FBuildingEnhancementDefinition& Def = Pair.Value;
        if (UBuildingEnhancementHelper::IsEnhancementVisibleForCompanyType(Def.Category, CompanyType))
        {
            Result.Add(Def);
        }
    }

    // SortOrder 오름차순 정렬 — DT_BuildingEnhancementDefinition 의 SortOrder 값이 단일 진실 원천.
    // 해금 레벨 순서와 맞추려면 CSV 에서 SortOrder 를 (UnlockLevel * 10 + 카테고리 순서) 형태로 지정.
    Result.Sort([](const FBuildingEnhancementDefinition& A, const FBuildingEnhancementDefinition& B)
    {
        if (A.SortOrder != B.SortOrder) return A.SortOrder < B.SortOrder;
        return static_cast<uint8>(A.EnhancementType) < static_cast<uint8>(B.EnhancementType);
    });

    return Result;
}

// ===== World Factory Upgrade Definition =====

void UTableManagerSubsystem::InitializeWorldFactoryUpgradeDefinitionTable()
{
    if (!WorldFactoryUpgradeDefinitionDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] WorldFactoryUpgradeDefinitionDataTable is NULL - 세계지도 공장 강화 슬롯 비어 보일 수 있음"));
        return;
    }

    WorldFactoryUpgradeDefinitionTable.Empty();

    TArray<FName> RowNames = WorldFactoryUpgradeDefinitionDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FWorldFactoryUpgradeDefinition* Row = WorldFactoryUpgradeDefinitionDataTable->FindRow<FWorldFactoryUpgradeDefinition>(
            RowName, TEXT("InitializeWorldFactoryUpgradeDefinitionTable"));
        if (Row)
        {
            WorldFactoryUpgradeDefinitionTable.Add(Row->UpgradeType, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] WorldFactoryUpgradeDefinition Table Initialized (%d entries)"),
        WorldFactoryUpgradeDefinitionTable.Num());
}

bool UTableManagerSubsystem::GetWorldFactoryUpgradeDefinition(EWorldFactoryUpgradeType Type, FWorldFactoryUpgradeDefinition& OutDef) const
{
    if (const FWorldFactoryUpgradeDefinition* Found = WorldFactoryUpgradeDefinitionTable.Find(Type))
    {
        OutDef = *Found;
        return true;
    }
    return false;
}

TArray<FWorldFactoryUpgradeDefinition> UTableManagerSubsystem::GetAllWorldFactoryUpgradeDefinitions() const
{
    TArray<FWorldFactoryUpgradeDefinition> Result;
    Result.Reserve(WorldFactoryUpgradeDefinitionTable.Num());

    for (const TPair<EWorldFactoryUpgradeType, FWorldFactoryUpgradeDefinition>& Pair : WorldFactoryUpgradeDefinitionTable)
    {
        Result.Add(Pair.Value);
    }

    Result.Sort([](const FWorldFactoryUpgradeDefinition& A, const FWorldFactoryUpgradeDefinition& B)
    {
        if (A.SortOrder != B.SortOrder) return A.SortOrder < B.SortOrder;
        return static_cast<uint8>(A.UpgradeType) < static_cast<uint8>(B.UpgradeType);
    });

    return Result;
}

// ===== Mine Upgrade Definition =====

void UTableManagerSubsystem::InitializeMineUpgradeDefinitionTable()
{
    if (!MineUpgradeDefinitionDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] MineUpgradeDefinitionDataTable is NULL - 세계지도 채광 강화 슬롯 비어 보일 수 있음"));
        return;
    }

    MineUpgradeDefinitionTable.Empty();

    TArray<FName> RowNames = MineUpgradeDefinitionDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FMineUpgradeDefinition* Row = MineUpgradeDefinitionDataTable->FindRow<FMineUpgradeDefinition>(
            RowName, TEXT("InitializeMineUpgradeDefinitionTable"));
        if (Row)
        {
            MineUpgradeDefinitionTable.Add(Row->UpgradeType, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] MineUpgradeDefinition Table Initialized (%d entries)"),
        MineUpgradeDefinitionTable.Num());
}

bool UTableManagerSubsystem::GetMineUpgradeDefinition(EMineUpgradeType Type, FMineUpgradeDefinition& OutDef) const
{
    if (const FMineUpgradeDefinition* Found = MineUpgradeDefinitionTable.Find(Type))
    {
        OutDef = *Found;
        return true;
    }
    return false;
}

TArray<FMineUpgradeDefinition> UTableManagerSubsystem::GetAllMineUpgradeDefinitions() const
{
    TArray<FMineUpgradeDefinition> Result;
    Result.Reserve(MineUpgradeDefinitionTable.Num());

    for (const TPair<EMineUpgradeType, FMineUpgradeDefinition>& Pair : MineUpgradeDefinitionTable)
    {
        Result.Add(Pair.Value);
    }

    Result.Sort([](const FMineUpgradeDefinition& A, const FMineUpgradeDefinition& B)
    {
        if (A.SortOrder != B.SortOrder) return A.SortOrder < B.SortOrder;
        return static_cast<uint8>(A.UpgradeType) < static_cast<uint8>(B.UpgradeType);
    });

    return Result;
}

// ===== Factory Upgrade Definition =====

void UTableManagerSubsystem::InitializeFactoryAppearanceTable()
{
    FactoryAppearanceTable.Reset();
    if (!FactoryAppearanceDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] DT_FactoryAppearance is missing"));
        return;
    }

    FFactoryUpgradeDefinition ExpansionDefinition;
    if (!GetFactoryUpgradeDefinition(EFactoryUpgradeType::FactoryExpansion, ExpansionDefinition)
        || ExpansionDefinition.MaxLevel < 1)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] FactoryExpansion definition is missing or invalid"));
        return;
    }

    for (const FName& RowName : FactoryAppearanceDataTable->GetRowNames())
    {
        const FFactoryAppearanceRow* Row = FactoryAppearanceDataTable->FindRow<FFactoryAppearanceRow>(
            RowName, TEXT("Factory appearance cache"));
        if (!Row || Row->Level < 1 || Row->Level > ExpansionDefinition.MaxLevel || Row->Mesh.IsNull()
            || Row->LaborerCapacity <= 0
            || FactoryAppearanceTable.Contains(Row->Level))
        {
            UE_LOG(LogTemp, Warning, TEXT("[TableManager] Invalid factory appearance row: %s"), *RowName.ToString());
            FactoryAppearanceTable.Reset();
            return;
        }
        FactoryAppearanceTable.Add(Row->Level, *Row);
    }
    if (FactoryAppearanceTable.Num() != ExpansionDefinition.MaxLevel)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManager] Factory appearance levels are incomplete"));
        FactoryAppearanceTable.Reset();
    }
}

const FFactoryAppearanceRow* UTableManagerSubsystem::FindFactoryAppearance(int32 Level) const
{
    return FactoryAppearanceTable.Find(Level);
}

void UTableManagerSubsystem::InitializeFactoryUpgradeDefinitionTable()
{
    if (!FactoryUpgradeDefinitionDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] FactoryUpgradeDefinitionDataTable is NULL - Factory 강화 슬롯 비어 보일 수 있음"));
        return;
    }

    FactoryUpgradeDefinitionTable.Empty();

    TArray<FName> RowNames = FactoryUpgradeDefinitionDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FFactoryUpgradeDefinition* Row = FactoryUpgradeDefinitionDataTable->FindRow<FFactoryUpgradeDefinition>(
            RowName, TEXT("InitializeFactoryUpgradeDefinitionTable"));
        if (Row)
        {
            FactoryUpgradeDefinitionTable.Add(Row->UpgradeType, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] FactoryUpgradeDefinition Table Initialized (%d entries)"),
        FactoryUpgradeDefinitionTable.Num());
}

bool UTableManagerSubsystem::GetFactoryUpgradeDefinition(EFactoryUpgradeType Type, FFactoryUpgradeDefinition& OutDef) const
{
    if (const FFactoryUpgradeDefinition* Found = FactoryUpgradeDefinitionTable.Find(Type))
    {
        OutDef = *Found;
        return true;
    }
    return false;
}

TArray<FFactoryUpgradeDefinition> UTableManagerSubsystem::GetAllFactoryUpgradeDefinitions() const
{
    TArray<FFactoryUpgradeDefinition> Result;
    Result.Reserve(FactoryUpgradeDefinitionTable.Num());

    for (const TPair<EFactoryUpgradeType, FFactoryUpgradeDefinition>& Pair : FactoryUpgradeDefinitionTable)
    {
        Result.Add(Pair.Value);
    }

    Result.Sort([](const FFactoryUpgradeDefinition& A, const FFactoryUpgradeDefinition& B)
    {
        if (A.SortOrder != B.SortOrder) return A.SortOrder < B.SortOrder;
        return static_cast<uint8>(A.UpgradeType) < static_cast<uint8>(B.UpgradeType);
    });

    return Result;
}

// ========== Building Trait (BUILDING_TRAIT_SYSTEM v1.1) ==========

void UTableManagerSubsystem::InitializeBuildingTraitTable()
{
    if (!BuildingTraitDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] BuildingTraitDataTable is NULL"));
        return;
    }

    BuildingTraitTable.Empty();

    TArray<FName> RowNames = BuildingTraitDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FBuildingTraitTableRow* Row = BuildingTraitDataTable->FindRow<FBuildingTraitTableRow>(
            RowName, TEXT("InitializeBuildingTraitTable"));
        if (Row)
        {
            // CSV 의 TraitID 컬럼이 비어있을 수 있으므로 RowName 으로 강제 동기화
            FBuildingTraitTableRow Copy = *Row;
            Copy.TraitID = RowName;
            BuildingTraitTable.Add(RowName, Copy);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] BuildingTrait Table Initialized (%d entries)"),
        BuildingTraitTable.Num());
}

void UTableManagerSubsystem::InitializeBuildingTraitSetBonusTable()
{
    if (!BuildingTraitSetBonusDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] BuildingTraitSetBonusDataTable is NULL"));
        return;
    }

    BuildingTraitSetBonusTableMap.Empty();

    TArray<FName> RowNames = BuildingTraitSetBonusDataTable->GetRowNames();
    for (const FName& RowName : RowNames)
    {
        FBuildingTraitSetBonus* Row = BuildingTraitSetBonusDataTable->FindRow<FBuildingTraitSetBonus>(
            RowName, TEXT("InitializeBuildingTraitSetBonusTable"));
        if (Row)
        {
            FIntPoint Key(static_cast<int32>(Row->Category), Row->RequiredCount);
            BuildingTraitSetBonusTableMap.Add(Key, *Row);
        }
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] BuildingTraitSetBonus Table Initialized (%d entries)"),
        BuildingTraitSetBonusTableMap.Num());
}

bool UTableManagerSubsystem::GetBuildingTraitData(FName TraitID, FBuildingTraitTableRow& OutRow) const
{
    if (const FBuildingTraitTableRow* Found = BuildingTraitTable.Find(TraitID))
    {
        OutRow = *Found;
        return true;
    }
    return false;
}

TArray<FBuildingTraitTableRow> UTableManagerSubsystem::GetAllBuildingTraits() const
{
    TArray<FBuildingTraitTableRow> Result;
    Result.Reserve(BuildingTraitTable.Num());
    for (const TPair<FName, FBuildingTraitTableRow>& Pair : BuildingTraitTable)
    {
        Result.Add(Pair.Value);
    }
    Result.Sort([](const FBuildingTraitTableRow& A, const FBuildingTraitTableRow& B)
    {
        return A.SortOrder < B.SortOrder;
    });
    return Result;
}

TArray<FBuildingTraitTableRow> UTableManagerSubsystem::GetBuildingTraitsByRarity(ELootBoxRarity Rarity) const
{
    TArray<FBuildingTraitTableRow> Result;
    for (const TPair<FName, FBuildingTraitTableRow>& Pair : BuildingTraitTable)
    {
        if (Pair.Value.Rarity == Rarity)
        {
            Result.Add(Pair.Value);
        }
    }
    return Result;
}

TArray<FBuildingTraitTableRow> UTableManagerSubsystem::GetBuildingTraitsByCategory(EBuildingTraitCategory Category) const
{
    TArray<FBuildingTraitTableRow> Result;
    for (const TPair<FName, FBuildingTraitTableRow>& Pair : BuildingTraitTable)
    {
        if (Pair.Value.Category == Category)
        {
            Result.Add(Pair.Value);
        }
    }
    Result.Sort([](const FBuildingTraitTableRow& A, const FBuildingTraitTableRow& B)
    {
        if (A.Rarity != B.Rarity) return static_cast<uint8>(A.Rarity) < static_cast<uint8>(B.Rarity);
        return A.SortOrder < B.SortOrder;
    });
    return Result;
}

bool UTableManagerSubsystem::GetBuildingTraitSetBonus(EBuildingTraitCategory Category, int32 RequiredCount, FBuildingTraitSetBonus& OutRow) const
{
    FIntPoint Key(static_cast<int32>(Category), RequiredCount);
    if (const FBuildingTraitSetBonus* Found = BuildingTraitSetBonusTableMap.Find(Key))
    {
        OutRow = *Found;
        return true;
    }
    return false;
}

TArray<FBuildingTraitSetBonus> UTableManagerSubsystem::GetBuildingTraitSetBonusesByCategory(EBuildingTraitCategory Category) const
{
    TArray<FBuildingTraitSetBonus> Result;
    for (const TPair<FIntPoint, FBuildingTraitSetBonus>& Pair : BuildingTraitSetBonusTableMap)
    {
        if (Pair.Value.Category == Category)
        {
            Result.Add(Pair.Value);
        }
    }
    Result.Sort([](const FBuildingTraitSetBonus& A, const FBuildingTraitSetBonus& B)
    {
        return A.RequiredCount < B.RequiredCount;
    });
    return Result;
}

// ========== Office Starter Preset Table ==========

void UTableManagerSubsystem::InitializeOfficeStarterPresetTable()
{
    if (!OfficeStarterPresetDataTable)
    {
        UE_LOG(LogTemp, Error, TEXT("[TableManagerSubsystem] OfficeStarterPresetDataTable is NULL"));
        return;
    }
    OfficeStarterPresetTable.Empty();
    for (const FName& RowName : OfficeStarterPresetDataTable->GetRowNames())
    {
        if (FOfficeStarterPresetRow* Row = OfficeStarterPresetDataTable->FindRow<FOfficeStarterPresetRow>(RowName, TEXT("")))
        {
            FOfficeStarterPresetRow Cached = *Row;
            Cached.RowName = RowName;   // 런타임 자기 식별
            OfficeStarterPresetTable.Add(RowName, Cached);
        }
    }
}

FOfficeStarterPresetRow UTableManagerSubsystem::GetStarterPresetRow(FName RowName, bool& bOutSuccess) const
{
    if (const FOfficeStarterPresetRow* Found = OfficeStarterPresetTable.Find(RowName))
    {
        bOutSuccess = true;
        return *Found;
    }
    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] StarterPresetRow not found: %s"), *RowName.ToString());
    bOutSuccess = false;
    return FOfficeStarterPresetRow();
}

FOfficeStarterPresetRow UTableManagerSubsystem::GetStarterPresetForBuilding(int32 FootprintCells, int32 BuildingIndex, bool& bOutSuccess) const
{
    auto Collect = [this](int32 Cells, TArray<const FOfficeStarterPresetRow*>& Out)
    {
        for (const TPair<FName, FOfficeStarterPresetRow>& Pair : OfficeStarterPresetTable)
        {
            if (Pair.Value.FootprintCells == Cells)
            {
                Out.Add(&Pair.Value);
            }
        }
    };

    TArray<const FOfficeStarterPresetRow*> Variants;
    int32 UsedCells = FMath::Max(1, FootprintCells);
    Collect(UsedCells, Variants);
    while (Variants.Num() == 0 && UsedCells > 1)   // 정확 버킷 없으면 더 작은 버킷으로 폴백
    {
        --UsedCells;
        Collect(UsedCells, Variants);
    }
    if (Variants.Num() == 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] No StarterPreset for cells %d"), FootprintCells);
        bOutSuccess = false;
        return FOfficeStarterPresetRow();
    }

    Variants.Sort([](const FOfficeStarterPresetRow& A, const FOfficeStarterPresetRow& B) { return A.Variant < B.Variant; });
    const int32 Pick = FMath::Abs(BuildingIndex) % Variants.Num();
    bOutSuccess = true;
    return *Variants[Pick];
}

// ========== Industry Mood Palette Table ==========

void UTableManagerSubsystem::InitializeIndustryMoodPaletteTable()
{
    if (!IndustryMoodPaletteDataTable)
    {
        UE_LOG(LogTemp, Error, TEXT("[TableManagerSubsystem] IndustryMoodPaletteDataTable is NULL"));
        return;
    }
    IndustryMoodPaletteTable.Empty();
    for (const FName& RowName : IndustryMoodPaletteDataTable->GetRowNames())
    {
        if (FIndustryMoodPaletteRow* Row = IndustryMoodPaletteDataTable->FindRow<FIndustryMoodPaletteRow>(RowName, TEXT("")))
        {
            IndustryMoodPaletteTable.Add(RowName, *Row);
        }
    }
}

FIndustryMoodPaletteRow UTableManagerSubsystem::GetIndustryMoodPalette(ECompanyType Industry, bool& bOutSuccess) const
{
    for (const auto& Pair : IndustryMoodPaletteTable)
    {
        if (Pair.Value.Industry == Industry)
        {
            bOutSuccess = true;
            return Pair.Value;
        }
    }
    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] No IndustryMoodPalette for %s"), *CompanyTypeToString(Industry));
    bOutSuccess = false;
    return FIndustryMoodPaletteRow();
}

// ========== GDS Core Loop 데이터층 (착수 발견형) ==========
// 산업 키 토큰은 위 익명 namespace 의 CompanyTypeToRowToken("Game"/"IT"/... ) 재사용.
// CSV Industry(FString) → StringToCompanyType → ECompanyType 로 정규화하여 캐싱.

void UTableManagerSubsystem::InitializeProjectGenreTable()
{
    if (!ProjectGenreDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] ProjectGenreDataTable is NULL - DT_ProjectGenre 미생성 가능. GetUnlockedGenres 는 빈 목록 반환"));
        return;
    }

    ProjectGenreRows.Empty();

    for (const FName& RowName : ProjectGenreDataTable->GetRowNames())
    {
        const FProjectGenreRow* Row = ProjectGenreDataTable->FindRow<FProjectGenreRow>(RowName, TEXT("InitializeProjectGenreTable"));
        if (!Row) continue;
        ProjectGenreRows.Add(*Row);
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] ProjectGenreRows Initialized (%d entries)"), ProjectGenreRows.Num());
}

void UTableManagerSubsystem::InitializeTierRankTitleTable()
{
    if (!TierRankTitleDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] TierRankTitleDataTable is NULL - DT_TierRankTitle 미생성 가능. GetTierRankTitle 는 빈 FText 반환"));
        return;
    }

    TierRankTitleRows.Empty();

    for (const FName& RowName : TierRankTitleDataTable->GetRowNames())
    {
        const FTierRankTitleRow* Row = TierRankTitleDataTable->FindRow<FTierRankTitleRow>(RowName, TEXT("InitializeTierRankTitleTable"));
        if (!Row) continue;
        TierRankTitleRows.Add(*Row);
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] TierRankTitleRows Initialized (%d entries)"), TierRankTitleRows.Num());
}

FText UTableManagerSubsystem::GetTierRankTitle(ECompanyType Industry, int32 Tier) const
{
    for (const FTierRankTitleRow& Row : TierRankTitleRows)
    {
        if (Row.Tier == Tier && StringToCompanyType(Row.Industry) == Industry)
        {
            return Row.Title;
        }
    }
    return FText::GetEmpty();
}

void UTableManagerSubsystem::InitializeIndustryProfileTable()
{
    if (!IndustryProfileDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] IndustryProfileDataTable is NULL - DT_IndustryProfile 미생성 가능. GetIndustryProfile 는 실패 반환"));
        return;
    }

    IndustryProfileMap.Empty();

    for (const FName& RowName : IndustryProfileDataTable->GetRowNames())
    {
        const FIndustryProfileRow* Row = IndustryProfileDataTable->FindRow<FIndustryProfileRow>(RowName, TEXT("InitializeIndustryProfileTable"));
        if (!Row) continue;

        const ECompanyType IndustryType = StringToCompanyType(Row->Industry);
        if (IndustryType == ECompanyType::None)
        {
            UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] IndustryProfile row '%s' 의 Industry '%s' 미인식 - 스킵"), *RowName.ToString(), *Row->Industry);
            continue;
        }
        IndustryProfileMap.Add(IndustryType, *Row);
    }

    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] IndustryProfileMap Initialized (%d entries)"), IndustryProfileMap.Num());
}

TArray<FName> UTableManagerSubsystem::GetUnlockedGenres(ECompanyType Industry, int32 Tier) const
{
    TArray<FName> Result;
    for (const FProjectGenreRow& Row : ProjectGenreRows)
    {
        if (Row.UnlockTier <= Tier && StringToCompanyType(Row.Industry) == Industry)
        {
            Result.AddUnique(Row.Genre);
        }
    }
    return Result;
}

bool UTableManagerSubsystem::GetGenreInfo(ECompanyType Industry, FName Genre, FProjectGenreRow& OutRow) const
{
    for (const FProjectGenreRow& Row : ProjectGenreRows)
    {
        if (Row.Genre == Genre && StringToCompanyType(Row.Industry) == Industry)
        {
            OutRow = Row;
            return true;
        }
    }
    return false;
}

FIndustryProfileRow UTableManagerSubsystem::GetIndustryProfile(ECompanyType Industry, bool& bOutSuccess) const
{
    if (const FIndustryProfileRow* Found = IndustryProfileMap.Find(Industry))
    {
        bOutSuccess = true;
        return *Found;
    }
    bOutSuccess = false;
    return FIndustryProfileRow();
}

FText UTableManagerSubsystem::PickProjectName(ECompanyType Industry, FName Genre, FName Material) const
{
    const int32 IndustryInt = static_cast<int32>(Industry);
    for (const auto& Pair : AllProjectTable)
    {
        if (Pair.Key.X != IndustryInt) continue;

        const FProjectData& Data = Pair.Value;
        if (Data.Genre == Genre && Data.Material == Material && !Data.ProjectName.IsEmpty())
        {
            return Data.ProjectName;
        }
    }
    return FText::GetEmpty();
}

TArray<FProjectGenreRow> UTableManagerSubsystem::GetGenresForIndustry(ECompanyType Industry) const
{
    TArray<FProjectGenreRow> Result;
    for (const FProjectGenreRow& Row : ProjectGenreRows)
    {
        if (StringToCompanyType(Row.Industry) == Industry)
        {
            Result.Add(Row);
        }
    }
    Result.Sort([](const FProjectGenreRow& A, const FProjectGenreRow& B)
    {
        if (A.UnlockTier != B.UnlockTier) { return A.UnlockTier < B.UnlockTier; }
        return A.Complexity < B.Complexity;
    });
    return Result;
}

void UTableManagerSubsystem::InitializeCriticDisplayTable()
{
    if (!CriticDisplayDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] CriticDisplayDataTable is NULL - DT_CriticDisplay 미생성 가능. GetCriticNames 는 빈 배열 반환"));
        return;
    }

    CriticDisplayMap.Empty();
    for (const FName& RowName : CriticDisplayDataTable->GetRowNames())
    {
        const FCriticDisplayRow* Row = CriticDisplayDataTable->FindRow<FCriticDisplayRow>(RowName, TEXT("InitializeCriticDisplayTable"));
        if (!Row) continue;
        const ECompanyType IndustryType = StringToCompanyType(Row->Industry);
        if (IndustryType == ECompanyType::None) continue;
        CriticDisplayMap.Add(IndustryType, *Row);
    }
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] CriticDisplayMap Initialized (%d entries)"), CriticDisplayMap.Num());
}

TArray<FText> UTableManagerSubsystem::GetCriticNames(ECompanyType Industry) const
{
    TArray<FText> Result;
    if (const FCriticDisplayRow* Found = CriticDisplayMap.Find(Industry))
    {
        Result.Add(Found->Critic1);
        Result.Add(Found->Critic2);
        Result.Add(Found->Critic3);
        Result.Add(Found->Critic4);
    }
    return Result;
}

TArray<TArray<EProductionDiscipline>> UTableManagerSubsystem::GetCriticFocus(ECompanyType Industry) const
{
    TArray<TArray<EProductionDiscipline>> Result;
    const FCriticDisplayRow* Found = CriticDisplayMap.Find(Industry);
    if (!Found) { return Result; }

    const FString* FocusStrs[4] = { &Found->Critic1Focus, &Found->Critic2Focus, &Found->Critic3Focus, &Found->Critic4Focus };
    const UEnum* Enum = StaticEnum<EProductionDiscipline>();
    for (const FString* FocusStr : FocusStrs)
    {
        TArray<EProductionDiscipline> Focus;
        TArray<FString> Parts;
        FocusStr->ParseIntoArray(Parts, TEXT(","));
        for (FString& Part : Parts)
        {
            Part.TrimStartAndEndInline();
            const int64 Value = Enum->GetValueByNameString(Part);
            if (Value != INDEX_NONE && Value >= 0 && Value < static_cast<int64>(EProductionDiscipline::Count))
            {
                Focus.Add(static_cast<EProductionDiscipline>(Value));
            }
            else if (!Part.IsEmpty())
            {
                UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] GetCriticFocus: 직능 식별자 오타 '%s' — 무시"), *Part);
            }
        }
        Result.Add(MoveTemp(Focus));
    }
    return Result;
}

void UTableManagerSubsystem::InitializeReviewCommentTable()
{
    if (!ReviewCommentDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] ReviewCommentDataTable is NULL - DT_ReviewComment 미생성 가능. GetReviewComments 는 빈 결과 반환"));
        return;
    }

    ReviewCommentRows.Empty();
    for (const FName& RowName : ReviewCommentDataTable->GetRowNames())
    {
        const FReviewCommentRow* Row = ReviewCommentDataTable->FindRow<FReviewCommentRow>(RowName, TEXT("InitializeReviewCommentTable"));
        if (!Row) continue;
        ReviewCommentRows.Add(*Row);
    }
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] ReviewCommentRows Initialized (%d entries)"), ReviewCommentRows.Num());
}

FString UTableManagerSubsystem::ApplyReviewTokens(const FString& In, const FReviewTokenValues& Tokens)
{
    FString Out = In;
    // 토큰 뒤 조사까지 받침에 맞춰 교정 — CSV 는 "{최저분야}가" 처럼 한 쪽만 적는다("기획가" 방지)
    KoreanJosa::ReplaceTokenWithJosa(Out, TEXT("{프로젝트}"), Tokens.ProjectName);
    KoreanJosa::ReplaceTokenWithJosa(Out, TEXT("{장르}"), Tokens.GenreText);
    KoreanJosa::ReplaceTokenWithJosa(Out, TEXT("{최고분야}"), Tokens.BestStepName);
    KoreanJosa::ReplaceTokenWithJosa(Out, TEXT("{최저분야}"), Tokens.WorstStepName);
    KoreanJosa::ReplaceTokenWithJosa(Out, TEXT("{산업}"), Tokens.IndustryText);
    return Out;
}

void UTableManagerSubsystem::GetReviewComments(FName CommentSlot, ECompanyType Industry, FName Band,
    const TSet<FName>& ActiveContexts, int32 Count, const FReviewTokenValues& Tokens,
    TArray<FText>& OutNicks, TArray<FText>& OutComments) const
{
    OutNicks.Empty();
    OutComments.Empty();

    // 필터: Slot+Band 일치, Context 는 None 이거나 활성 집합에 포함
    const FString IndustryToken = CompanyTypeToRowToken(Industry);
    TArray<const FReviewCommentRow*> IndustryPool;
    TArray<const FReviewCommentRow*> CommonPool;
    for (const FReviewCommentRow& Row : ReviewCommentRows)
    {
        if (Row.Slot != CommentSlot || Row.Band != Band) { continue; }
        const bool bContextOk = Row.Context.IsNone() || Row.Context == FName(TEXT("None"))
            || ActiveContexts.Contains(Row.Context);
        if (!bContextOk) { continue; }
        if (Row.Industry == IndustryToken) { IndustryPool.Add(&Row); }
        else if (Row.Industry.IsEmpty()) { CommonPool.Add(&Row); }
    }

    auto ShufflePool = [](TArray<const FReviewCommentRow*>& Pool)
    {
        for (int32 Index = Pool.Num() - 1; Index > 0; --Index)
        {
            Pool.Swap(Index, FMath::RandRange(0, Index));
        }
    };
    ShufflePool(IndustryPool);
    ShufflePool(CommonPool);

    // 산업 전용 1행 보장(있으면) — 전용 행을 전부 앞세우면 매번 같은 행이 반복되므로 1행만 확정하고
    // 나머지는 공용+잔여 산업 행을 섞어 뽑는다. 마지막에 전체를 다시 섞어 산업 행 위치도 랜덤화.
    TArray<const FReviewCommentRow*> Picked;
    if (IndustryPool.Num() > 0 && Count > 0)
    {
        Picked.Add(IndustryPool[0]);
        IndustryPool.RemoveAt(0);
    }
    TArray<const FReviewCommentRow*> Rest = MoveTemp(CommonPool);
    Rest.Append(IndustryPool);
    ShufflePool(Rest);
    for (const FReviewCommentRow* Row : Rest)
    {
        if (Picked.Num() >= Count) { break; }
        Picked.Add(Row);
    }
    ShufflePool(Picked);

    if (Picked.Num() == 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] GetReviewComments: 풀 비어있음 (Slot=%s Band=%s Industry=%s)"),
            *CommentSlot.ToString(), *Band.ToString(), *IndustryToken);
        return;
    }

    for (const FReviewCommentRow* Row : Picked)
    {
        OutNicks.Add(Row->Nick);
        OutComments.Add(FText::FromString(ApplyReviewTokens(Row->Comment.ToString(), Tokens)));
    }
}

void UTableManagerSubsystem::InitializeLaunchLootBandTable()
{
    LaunchLootBandMap.Empty();
    if (!LaunchLootBandDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] LaunchLootBandDataTable is NULL - 판정 라벨은 빈 값으로 표시됨"));
        return;
    }
    for (const FName& RowName : LaunchLootBandDataTable->GetRowNames())
    {
        if (FLaunchLootBandRow* Row = LaunchLootBandDataTable->FindRow<FLaunchLootBandRow>(RowName, TEXT("InitializeLaunchLootBandTable")))
        {
            LaunchLootBandMap.Add(RowName, *Row);
        }
    }
    UE_LOG(LogTemp, Log, TEXT("[TableManagerSubsystem] LaunchLootBand Table Initialized (%d entries)"), LaunchLootBandMap.Num());
}

bool UTableManagerSubsystem::GetLaunchLootBand(FName Key, FLaunchLootBandRow& OutRow) const
{
    if (const FLaunchLootBandRow* Found = LaunchLootBandMap.Find(Key))
    {
        OutRow = *Found;
        return true;
    }
    UE_LOG(LogTemp, Warning, TEXT("[TableManagerSubsystem] LaunchLootBand row missing: %s"), *Key.ToString());
    return false;
}

void UTableManagerSubsystem::InitializeEmployeeEquipmentTables()
{
    EmployeeEquipmentDefinitions.Reset();
    if (EmployeeEquipmentDefinitionDataTable)
    {
        for (const FName& RowId : EmployeeEquipmentDefinitionDataTable->GetRowNames())
            if (const FEmployeeEquipmentDefinitionRow* Row = EmployeeEquipmentDefinitionDataTable->FindRow<FEmployeeEquipmentDefinitionRow>(RowId, TEXT("EquipmentCatalog"))) EmployeeEquipmentDefinitions.Add(RowId, *Row);
    }
    else UE_LOG(LogTemp, Warning, TEXT("[EquipmentCatalog] Missing DT_EmployeeEquipmentDefinition"));
    EmployeeEquipmentEffects.Reset();
    if (EmployeeEquipmentEffectDataTable)
    {
        for (const FName& RowId : EmployeeEquipmentEffectDataTable->GetRowNames())
            if (const FEmployeeEquipmentEffectRow* Row = EmployeeEquipmentEffectDataTable->FindRow<FEmployeeEquipmentEffectRow>(RowId, TEXT("EquipmentCatalog"))) EmployeeEquipmentEffects.Add(RowId, *Row);
    }
    else UE_LOG(LogTemp, Warning, TEXT("[EquipmentCatalog] Missing DT_EmployeeEquipmentEffect"));
    EmployeeEquipmentAppearances.Reset();
    if (EmployeeEquipmentAppearanceDataTable)
    {
        for (const FName& RowId : EmployeeEquipmentAppearanceDataTable->GetRowNames())
            if (const FEmployeeEquipmentAppearanceRow* Row = EmployeeEquipmentAppearanceDataTable->FindRow<FEmployeeEquipmentAppearanceRow>(RowId, TEXT("EquipmentCatalog"))) EmployeeEquipmentAppearances.Add(RowId, *Row);
    }
    else UE_LOG(LogTemp, Warning, TEXT("[EquipmentCatalog] Missing DT_EmployeeEquipmentAppearance"));
    EmployeeEquipmentGrades.Reset();
    if (EmployeeEquipmentGradeDataTable)
    {
        for (const FName& RowId : EmployeeEquipmentGradeDataTable->GetRowNames())
            if (const FEmployeeEquipmentGradeRow* Row = EmployeeEquipmentGradeDataTable->FindRow<FEmployeeEquipmentGradeRow>(RowId, TEXT("EquipmentCatalog"))) EmployeeEquipmentGrades.Add(RowId, *Row);
    }
    else UE_LOG(LogTemp, Warning, TEXT("[EquipmentCatalog] Missing DT_EmployeeEquipmentGrade"));
    EmployeeEquipmentSlots.Reset();
    if (EmployeeEquipmentSlotDataTable)
    {
        for (const FName& RowId : EmployeeEquipmentSlotDataTable->GetRowNames())
            if (const FEmployeeEquipmentSlotRow* Row = EmployeeEquipmentSlotDataTable->FindRow<FEmployeeEquipmentSlotRow>(RowId, TEXT("EquipmentCatalog"))) EmployeeEquipmentSlots.Add(RowId, *Row);
    }
    else UE_LOG(LogTemp, Warning, TEXT("[EquipmentCatalog] Missing DT_EmployeeEquipmentSlot"));
    EmployeeEquipmentBanners.Reset();
    if (EmployeeEquipmentBannerDataTable)
    {
        for (const FName& RowId : EmployeeEquipmentBannerDataTable->GetRowNames())
            if (const FEmployeeEquipmentBannerRow* Row = EmployeeEquipmentBannerDataTable->FindRow<FEmployeeEquipmentBannerRow>(RowId, TEXT("EquipmentCatalog"))) EmployeeEquipmentBanners.Add(RowId, *Row);
    }
    else UE_LOG(LogTemp, Warning, TEXT("[EquipmentCatalog] Missing DT_EmployeeEquipmentBanner"));
    EmployeeEquipmentEconomies.Reset();
    if (EmployeeEquipmentEconomyDataTable)
    {
        for (const FName& RowId : EmployeeEquipmentEconomyDataTable->GetRowNames())
            if (const FEmployeeEquipmentEconomyRow* Row = EmployeeEquipmentEconomyDataTable->FindRow<FEmployeeEquipmentEconomyRow>(RowId, TEXT("EquipmentCatalog"))) EmployeeEquipmentEconomies.Add(RowId, *Row);
    }
    else UE_LOG(LogTemp, Warning, TEXT("[EquipmentCatalog] Missing DT_EmployeeEquipmentEconomy"));
}

void UTableManagerSubsystem::InitializeGachaBoxVisualTable()
{
    GachaBoxVisualTable.Empty();
    if (!GachaBoxVisualDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[GachaBoxVisual] DT_GachaBoxVisual 없음 — 뽑기 상자 그림이 빈 칸으로 나옵니다"));
        return;
    }

    for (const FName RowName : GachaBoxVisualDataTable->GetRowNames())
    {
        const FGachaBoxVisualRow* Row = GachaBoxVisualDataTable->FindRow<FGachaBoxVisualRow>(RowName, TEXT("InitializeGachaBoxVisualTable"));
        if (!Row)
        {
            continue;
        }
        if (GachaBoxVisualTable.Contains(Row->BoxType))
        {
            UE_LOG(LogTemp, Warning, TEXT("[GachaBoxVisual] %s 행이 %s 를 다시 정의해 무시합니다"),
                *RowName.ToString(), *UEnum::GetValueAsString(Row->BoxType));
            continue;
        }
        GachaBoxVisualTable.Add(Row->BoxType, *Row);
    }
}

const FGachaBoxVisualRow* UTableManagerSubsystem::GetGachaBoxVisual(EGachaBoxType BoxType) const
{
    if (const FGachaBoxVisualRow* Found = GachaBoxVisualTable.Find(BoxType))
    {
        return Found;
    }
    UE_LOG(LogTemp, Warning, TEXT("[GachaBoxVisual] %s 행 없음 — DT_GachaBoxVisual 재임포트 필요(상자 그림 빈 칸)"),
        *UEnum::GetValueAsString(BoxType));
    return nullptr;
}


void UTableManagerSubsystem::InitializeGachaIconBoundsTable()
{
    GachaIconBoundsTable.Empty();
    if (!GachaIconBoundsDataTable)
    {
        UE_LOG(LogTemp, Warning, TEXT("[GachaIconBounds] DT_GachaIconBounds 없음 — 카드 아이콘을 비웁니다"));
        return;
    }
    for (const FName RowName : GachaIconBoundsDataTable->GetRowNames())
    {
        const FGachaIconBoundsRow* Row = GachaIconBoundsDataTable->FindRow<FGachaIconBoundsRow>(RowName, TEXT("InitializeGachaIconBoundsTable"));
        if (!Row || !Row->HasValidBounds())
        {
            UE_LOG(LogTemp, Warning, TEXT("[GachaIconBounds] %s 텍스처/UV 오류"), *RowName.ToString());
            continue;
        }
        const FSoftObjectPath TexturePath = Row->Texture.ToSoftObjectPath();
        if (GachaIconBoundsTable.Contains(TexturePath))
        {
            UE_LOG(LogTemp, Warning, TEXT("[GachaIconBounds] %s 중복 텍스처: %s"), *RowName.ToString(), *TexturePath.ToString());
            continue;
        }
        GachaIconBoundsTable.Add(TexturePath, *Row);
    }
}

const FGachaIconBoundsRow* UTableManagerSubsystem::GetGachaIconBounds(const FSoftObjectPath& TexturePath) const
{
    if (const FGachaIconBoundsRow* Found = GachaIconBoundsTable.Find(TexturePath)) return Found;
    UE_LOG(LogTemp, Warning, TEXT("[GachaIconBounds] 행 없음: %s — DT_GachaIconBounds 재임포트 필요"), *TexturePath.ToString());
    return nullptr;
}

void UTableManagerSubsystem::InitializeGachaOddsTables()
{
    GachaRarityOdds.Empty();
    if (GachaRarityOddsDataTable)
    {
        for (const FName RowName : GachaRarityOddsDataTable->GetRowNames())
        {
            const FGachaRarityOddsRow* Row = GachaRarityOddsDataTable->FindRow<FGachaRarityOddsRow>(RowName, TEXT("InitializeGachaOddsTables"));
            if (!Row)
            {
                continue;
            }
            const float Sum = Row->GetSum();
            if (!FMath::IsNearlyEqual(Sum, 100.f, 0.01f))
            {
                UE_LOG(LogTemp, Warning, TEXT("[GachaOdds] %s 확률 합계 %.4f%% ― 100%% 이어야 합니다, 행을 버립니다(DT_GachaRarityOdds)"),
                    *RowName.ToString(), Sum);
                continue;
            }
            const bool bNormalAnchorRow = RowName.ToString().StartsWith(GachaOddsRows::RecruitNormalPrefix);
            if (bNormalAnchorRow != (Row->HRAnchor >= 0))
            {
                UE_LOG(LogTemp, Warning, TEXT("[GachaOdds] %s HRAnchor=%d ― 채용 일반 행만 0 이상, 나머지는 -1, 행을 버립니다"),
                    *RowName.ToString(), Row->HRAnchor);
                continue;
            }
            GachaRarityOdds.Add(RowName, *Row);
        }
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("[GachaOdds] DT_GachaRarityOdds 없음 ― 모든 뽑기 확률표가 비어 있습니다"));
    }

    GachaPityRules.Empty();
    if (GachaPityRuleDataTable)
    {
        for (const FName RowName : GachaPityRuleDataTable->GetRowNames())
        {
            const FGachaPityRuleRow* Row = GachaPityRuleDataTable->FindRow<FGachaPityRuleRow>(RowName, TEXT("InitializeGachaOddsTables"));
            if (!Row)
            {
                continue;
            }
            if (Row->HardPity > 0 && Row->SoftPityStart >= Row->HardPity)
            {
                UE_LOG(LogTemp, Warning, TEXT("[GachaOdds] %s 천장 SoftPityStart(%d) >= HardPity(%d), 행을 버립니다(DT_GachaPityRule)"),
                    *RowName.ToString(), Row->SoftPityStart, Row->HardPity);
                continue;
            }
            GachaPityRules.Add(RowName, *Row);
        }
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("[GachaOdds] DT_GachaPityRule 없음 ― 천장·마일리지 규칙이 비어 있습니다"));
    }

    // 표 자체가 없을 때는 위 Warning 하나로 충분하다
    if (GachaRarityOddsDataTable)
    {
        const FName RequiredOdds[] = {
            GachaOddsRows::RecruitAdvanced, GachaOddsRows::RecruitPremium,
            GachaOddsRows::TraitNormal, GachaOddsRows::TraitAdvanced,
            GachaOddsRows::SkinNormal, GachaOddsRows::SkinAdvanced,
            GachaOddsRows::PotentialMain, GachaOddsRows::PotentialAdditional };
        for (const FName& RowId : RequiredOdds)
        {
            if (!GachaRarityOdds.Contains(RowId))
            {
                UE_LOG(LogTemp, Warning, TEXT("[GachaOdds] 필수 확률 행 %s 없음 ― DT_GachaRarityOdds 재임포트 필요"), *RowId.ToString());
            }
        }
        if (GetRecruitNormalAnchors().Num() == 0)
        {
            UE_LOG(LogTemp, Warning, TEXT("[GachaOdds] %s* 행 없음 ― 채용 일반 확률표가 비어 있습니다"), GachaOddsRows::RecruitNormalPrefix);
        }
    }
    if (GachaPityRuleDataTable)
    {
        const FName RequiredPity[] = {
            GachaOddsRows::PityRecruitAdvanced, GachaOddsRows::PityRecruitPremium,
            GachaOddsRows::PityTrait, GachaOddsRows::PitySkin };
        for (const FName& RowId : RequiredPity)
        {
            if (!GachaPityRules.Contains(RowId))
            {
                UE_LOG(LogTemp, Warning, TEXT("[GachaOdds] 필수 천장 행 %s 없음 ― DT_GachaPityRule 재임포트 필요"), *RowId.ToString());
            }
        }
    }
}

const FGachaRarityOddsRow* UTableManagerSubsystem::FindGachaRarityOdds(FName RowId) const
{
    if (const FGachaRarityOddsRow* Found = GachaRarityOdds.Find(RowId)) return Found;
    UE_LOG(LogTemp, Warning, TEXT("[GachaOdds] 확률 행 없음: %s ― DT_GachaRarityOdds 재임포트 필요"), *RowId.ToString());
    return nullptr;
}

const FGachaPityRuleRow* UTableManagerSubsystem::FindGachaPityRule(FName RowId) const
{
    if (const FGachaPityRuleRow* Found = GachaPityRules.Find(RowId)) return Found;
    UE_LOG(LogTemp, Warning, TEXT("[GachaOdds] 천장 행 없음: %s ― DT_GachaPityRule 재임포트 필요"), *RowId.ToString());
    return nullptr;
}

TArray<const FGachaRarityOddsRow*> UTableManagerSubsystem::GetRecruitNormalAnchors() const
{
    TArray<const FGachaRarityOddsRow*> Anchors;
    for (const TPair<FName, FGachaRarityOddsRow>& Pair : GachaRarityOdds)
    {
        if (Pair.Value.HRAnchor >= 0 && Pair.Key.ToString().StartsWith(GachaOddsRows::RecruitNormalPrefix))
        {
            Anchors.Add(&Pair.Value);
        }
    }
    Anchors.Sort([](const FGachaRarityOddsRow& A, const FGachaRarityOddsRow& B) { return A.HRAnchor < B.HRAnchor; });
    return Anchors;
}
