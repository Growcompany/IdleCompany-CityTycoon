// Fill out your copyright notice in the Description page of Project Settings.

#include "Player/CGCheatManager.h"
#include "GameMode/CGGameModeBase.h"
#include "Core/CGGameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "Manager/EmployeeManager.h"
#include "Entity/Officeworker/Officeworker.h"
#include "Entity/Officeworker/EmployeeBehaviorComponent.h"
#include "Entity/Officeworker/FunnyOfficeworker.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/ProductionOrderManager.h"
#include "Manager/WorldFactoryManager.h"
#include "Manager/OverseasActions.h"
#include "Table/CountryInfoTable.h"
#include "Table/ProductRecipeTable.h"
#include "Manager/OfficeStageProgressManager.h"
#include "Manager/ProjectOperationManager.h"
#include "Manager/ItemInventoryManager.h"
#include "Manager/LaunchLootManagerSubsystem.h"
#include "Enum/WidgetType.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/SideContentSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Table/LoadingTipTable.h"
#include "Table/SkylineTowerTable.h"
#include "UI/Element/Effects/ScoreOrbContainerWidget.h"
#include "Blueprint/UserWidget.h"
#include "Engine/GameViewportClient.h"
#include "Data/ShippedRecord.h"
#include "Data/ProjectBoardData.h"
#include "Table/ProjectDataTable.h"
#include "Manager/MissionManagerSubsystem.h"
#include "Manager/GoalBoardSubsystem.h"
#include "Manager/PanelIntroSubsystem.h"
#include "Manager/DevPresetSeeder.h"
#include "Global/CGDevSettings.h"
#include "Manager/BuildingTraitManagerSubsystem.h"
#include "Table/BuildingTraitTable.h"
#include "Manager/CityAcquisitionManager.h"
#include "Manager/CityMapSubsystem.h"
#include "Manager/SpawnManager.h"
#include "Manager/EntityManager.h"
#include "Entity/Building/BuildingBaseActor.h"
#include "Entity/Building/BuildingDefaultSkin.h"
#include "Manager/UIManagerSubsystem.h"
#include "UI/Element/SideContent/BusinessTripCardWidget.h"
#include "UI/Panel/BusinessTripPanelWidget.h"
#include "UObject/UObjectIterator.h"
#include "UI/Panel/TrainingCenterPanelWidget.h"
#include "UI/UIBase.h"
#include "Containers/Ticker.h"
#include "UI/Panel/InGameLayerWidget.h"
#include "Player/MainMapPlayerController.h"
#include "Input/CommonUIActionRouterBase.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "Manager/MineManager.h"
#include "Manager/WorldMapManager.h"
#include "Office/OfficeManager.h"
#include "Office/OfficeInterior.h"
#include "Player/OfficeCameraPawn.h"
#include "Office/DecorationActor.h"
#include "TimeCycle/TimeCycleManager.h"
#include "TimeCycle/TimeCycleCode.h"
#include "TimeCycle/TimeCycleSky.h"
#include "Enum/CountryType.h"
#include "Entity/Factory/BrickFactory.h"
#include "Data/FactorySaveData.h"
#include "Data/FactoryUpgradeData.h"
#include "Data/FactoryUpgradeConfig.h"
#include "Enum/ResourceType.h"
#include "Enum/ItemType.h"
#include "Enum/LootBoxRarity.h"
#include "Table/BuildingSkinData.h"
#include "Kismet/GameplayStatics.h"
#include "Manager/GameClockSubsystem.h"
#include "Manager/PlayerSessionSubsystem.h"
#include "Manager/QuestSubsystem.h"
#include "Manager/AttendanceSubsystem.h"
#include "Manager/MailboxSubsystem.h"
#include "Manager/LiveOpsSubsystem.h"
#include "Data/LiveOpsRules.h"
#include "Data/GameClockRules.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
// CamInfo (카메라 측정) 용
#include "Player/PlayerCamera.h"
#include "Player/Components/MovementInputHandler.h"
#include "Player/Components/CameraFramingMath.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
// AuthGoogleProbe (Google ID 토큰 스파이크) · AuthStatus · AuthForgetToken 용
#include "Manager/FirebaseAuthSubsystem.h"
#include "Manager/CloudSaveSubsystem.h"
#include "Platform/GoogleSignInBridge.h"
#include "Utils/CloudHttp.h"
#include "Utils/CF1CaptureSavePolicy.h"
#include "Dom/JsonObject.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "Misc/Base64.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

DEFINE_LOG_CATEGORY_STATIC(LogCGCheat, Log, All);

void UCGCheatManager::InitCheatManager()
{
	Super::InitCheatManager();
	UE_LOG(LogCGCheat, Warning, TEXT("[CGCheat] CheatManager INITIALIZED — cheats are LIVE"));
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 8.0f, FColor::Green, TEXT("[CGCheat] CheatManager READY"));
	}
}

void UCGCheatManager::CheatPing()
{
	UE_LOG(LogCGCheat, Warning, TEXT("[CGCheat] PONG — console dispatch is working"));
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Yellow, TEXT("[CGCheat] PONG"));
	}
}

// ========== 경험치 관련 ==========

void UCGCheatManager::Exp(int32 Amount, int32 EmployeeID)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:Exp] GameInstance not found"));
		return;
	}

	UEmployeeManager* EmployeeMgr = GI->GetSubsystem<UEmployeeManager>();
	if (!EmployeeMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:Exp] EmployeeManager not found"));
		return;
	}

	int32 TargetID = (EmployeeID == -1) ? EmployeeMgr->GetSelectedEmployeeID() : EmployeeID;

	if (TargetID == -1)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:Exp] No employee selected. Usage: Exp [Amount] [EmployeeID]"));
		return;
	}

	FEmployeeInstance* Employee = EmployeeMgr->FindEmployee(TargetID);
	if (!Employee)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:Exp] Employee %d not found"), TargetID);
		return;
	}

	const double OldExp = EmployeeMgr->GetExperience(TargetID);
	int32 MaxExp = EmployeeMgr->GetMaxExperienceForLevel(Employee->Level);

	EmployeeMgr->AddExperience(TargetID, static_cast<float>(Amount));

	UE_LOG(LogTemp, Warning, TEXT("[Cheat:Exp] %s (ID:%d): %.1f -> %.1f / %d (Lv.%d)"),
		*Employee->EmployeeName, TargetID, OldExp, EmployeeMgr->GetExperience(TargetID), MaxExp, Employee->Level);

	if (EmployeeMgr->CanLevelUpEmployee(TargetID))
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:Exp] >>> LEVEL UP AVAILABLE!"));
	}
}

void UCGCheatManager::DistExp(int32 Amount, int32 QualityGradeValue)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:DistExp] GameInstance not found"));
		return;
	}

	int32 BuildingIndex = GI->GetCurrentManagedBuildingIndex();
	if (BuildingIndex == INDEX_NONE)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:DistExp] No building selected"));
		return;
	}

	UEmployeeManager* EmployeeMgr = GI->GetSubsystem<UEmployeeManager>();
	if (!EmployeeMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:DistExp] EmployeeManager not found"));
		return;
	}

	EQualityGrade Grade = static_cast<EQualityGrade>(FMath::Clamp(QualityGradeValue, 0, 5));

	UE_LOG(LogTemp, Warning, TEXT("[Cheat:DistExp] Distributing %d EXP (Grade: %s, x%.1f) to building %d"),
		Amount, *QualityGradeToAlphabetString(Grade), EmployeeMgr->GetQualityMultiplier(Grade), BuildingIndex);

	EmployeeMgr->DistributeExperienceToBuilding(BuildingIndex, static_cast<float>(Amount), Grade);
}

void UCGCheatManager::ExpStatus()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:ExpStatus] GameInstance not found"));
		return;
	}

	UEmployeeManager* EmployeeMgr = GI->GetSubsystem<UEmployeeManager>();
	if (!EmployeeMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:ExpStatus] EmployeeManager not found"));
		return;
	}

	UE_LOG(LogTemp, Warning, TEXT(""));
	UE_LOG(LogTemp, Warning, TEXT("========== Employee EXP Status =========="));

	const TArray<FEmployeeInstance>& EmployeeList = EmployeeMgr->GetAllEmployees();
	for (const FEmployeeInstance& Employee : EmployeeList)
	{
		int32 MaxExp = EmployeeMgr->GetMaxExperienceForLevel(Employee.Level);
		double Progress = (MaxExp > 0) ? (EmployeeMgr->GetExperience(Employee.EmployeeID) / MaxExp * 100.0) : 0.0;
		bool bCanLevelUp = EmployeeMgr->CanLevelUpEmployee(Employee.EmployeeID);

		UE_LOG(LogTemp, Warning, TEXT("  [%d] %s | Lv.%d | %.0f/%d (%.0f%%) | Bld:%d %s"),
			Employee.EmployeeID,
			*Employee.EmployeeName,
			Employee.Level,
			EmployeeMgr->GetExperience(Employee.EmployeeID),
			MaxExp,
			Progress,
			Employee.AssignedBuildingIndex,
			bCanLevelUp ? TEXT("<<< LEVEL UP!") : TEXT(""));
	}

	UE_LOG(LogTemp, Warning, TEXT("========================================="));
	UE_LOG(LogTemp, Warning, TEXT(""));
}

// ========== 자원 관련 ==========

void UCGCheatManager::Money(int64 Amount)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:Money] GameInstance not found"));
		return;
	}

	UResourceItemManager* ResourceMgr = GI->GetSubsystem<UResourceItemManager>();
	if (!ResourceMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:Money] ResourceItemManager not found"));
		return;
	}

	int64 OldAmount = ResourceMgr->GetResourceAmount(EResourceType::Money);
	ResourceMgr->StoreResource(EResourceType::Money, Amount);
	int64 NewAmount = ResourceMgr->GetResourceAmount(EResourceType::Money);

	UE_LOG(LogTemp, Warning, TEXT("[Cheat:Money] %lld -> %lld (+%lld)"), OldAmount, NewAmount, Amount);
}

void UCGCheatManager::ShowResources()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:ShowResources] GameInstance not found"));
		return;
	}

	UResourceItemManager* ResourceMgr = GI->GetSubsystem<UResourceItemManager>();
	if (!ResourceMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:ShowResources] ResourceItemManager not found"));
		return;
	}

	UE_LOG(LogTemp, Warning, TEXT(""));
	UE_LOG(LogTemp, Warning, TEXT("========== Resources =========="));
	UE_LOG(LogTemp, Warning, TEXT("  Money: %lld"), ResourceMgr->GetResourceAmount(EResourceType::Money));
	UE_LOG(LogTemp, Warning, TEXT("==============================="));
	UE_LOG(LogTemp, Warning, TEXT(""));
}

void UCGCheatManager::GrantRes(FString ScenarioRowName)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:GrantRes] GameInstance not found"));
		return;
	}

	UResourceItemManager* ResourceMgr = GI->GetSubsystem<UResourceItemManager>();
	if (!ResourceMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:GrantRes] ResourceItemManager not found"));
		return;
	}

	if (ScenarioRowName.IsEmpty())
	{
		ScenarioRowName = TEXT("Default");
	}

	const FName Row(*ScenarioRowName);
	const bool bOK = ResourceMgr->GrantTestResources(Row);

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:GrantRes] scenario='%s' result=%s"),
		*ScenarioRowName, bOK ? TEXT("OK") : TEXT("FAIL (DT_TestResourceScenarios 에 해당 RowName 확인)"));

	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f,
			bOK ? FColor::Green : FColor::Red,
			FString::Printf(TEXT("[GrantRes] %s %s"), *ScenarioRowName, bOK ? TEXT("applied") : TEXT("FAILED")));
	}
}

// ========== 직원 관련 ==========

void UCGCheatManager::ListEmp()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:ListEmp] GameInstance not found"));
		return;
	}

	UEmployeeManager* EmployeeMgr = GI->GetSubsystem<UEmployeeManager>();
	if (!EmployeeMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:ListEmp] EmployeeManager not found"));
		return;
	}

	int32 SelectedID = EmployeeMgr->GetSelectedEmployeeID();

	UE_LOG(LogTemp, Warning, TEXT(""));
	UE_LOG(LogTemp, Warning, TEXT("========== Employees =========="));

	const TArray<FEmployeeInstance>& EmployeeList = EmployeeMgr->GetAllEmployees();
	for (const FEmployeeInstance& Employee : EmployeeList)
	{
		EEmployeeRank Rank = UEmployeeTypeHelper::GetRankFromEnhancementLevel(Employee.EnhancementLevel);
		bool bSelected = (Employee.EmployeeID == SelectedID);

		UE_LOG(LogTemp, Warning, TEXT("  %s[%d] %s | %s | +%d | Bld:%d"),
			bSelected ? TEXT(">>> ") : TEXT("    "),
			Employee.EmployeeID,
			*Employee.EmployeeName,
			*EmployeeMgr->GetRankDisplayName(Rank),
			Employee.EnhancementLevel,
			Employee.AssignedBuildingIndex);
	}

	UE_LOG(LogTemp, Warning, TEXT("==============================="));
	UE_LOG(LogTemp, Warning, TEXT(""));
}

void UCGCheatManager::EmpName(int32 RarityValue, int32 Count)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:EmpName] GameInstance not found"));
		return;
	}

	UEmployeeManager* EmployeeMgr = GI->GetSubsystem<UEmployeeManager>();
	if (!EmployeeMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:EmpName] EmployeeManager not found"));
		return;
	}

	const ELootBoxRarity Rarity = static_cast<ELootBoxRarity>(FMath::Clamp(RarityValue, 0, 5));
	const int32 SafeCount = FMath::Clamp(Count, 1, 500);

	UE_LOG(LogTemp, Warning, TEXT(""));
	UE_LOG(LogTemp, Warning, TEXT("========== EmpName (Rarity %d, %d개) =========="), (int32)Rarity, SafeCount);

	for (int32 i = 0; i < SafeCount; ++i)
	{
		UE_LOG(LogTemp, Warning, TEXT("  %s"), *EmployeeMgr->GenerateRandomName(Rarity));
	}

	UE_LOG(LogTemp, Warning, TEXT("=============================================="));
}

void UCGCheatManager::SetRank(int32 EnhancementLevel)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SetRank] GameInstance not found"));
		return;
	}

	UEmployeeManager* EmployeeMgr = GI->GetSubsystem<UEmployeeManager>();
	if (!EmployeeMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SetRank] EmployeeManager not found"));
		return;
	}

	int32 SelectedID = EmployeeMgr->GetSelectedEmployeeID();
	if (SelectedID == -1)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SetRank] No employee selected"));
		return;
	}

	FEmployeeInstance* Employee = EmployeeMgr->FindEmployee(SelectedID);
	if (!Employee)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SetRank] Employee not found"));
		return;
	}

	int32 OldLevel = Employee->EnhancementLevel;
	Employee->EnhancementLevel = FMath::Clamp(EnhancementLevel, 0, 12);

	EEmployeeRank NewRank = UEmployeeTypeHelper::GetRankFromEnhancementLevel(Employee->EnhancementLevel);

	UE_LOG(LogTemp, Warning, TEXT("[Cheat:SetRank] %s: +%d -> +%d (%s)"),
		*Employee->EmployeeName, OldLevel, Employee->EnhancementLevel, *EmployeeMgr->GetRankDisplayName(NewRank));

	// 강화 레벨은 유효스탯(GetEnhanceStatBonus) 파생 경로라 운영 수익 캐시도 갱신 필요
	if (Employee->EnhancementLevel != OldLevel && Employee->AssignedBuildingIndex != INDEX_NONE)
	{
		if (UProjectOperationManager* OpMgr = GI->GetSubsystem<UProjectOperationManager>())
		{
			OpMgr->InvalidateStatBonusCache(Employee->AssignedBuildingIndex);
		}
	}

	// 외모 업데이트
	EmployeeMgr->UpdateOfficeworkerAppearance(SelectedID);
}

void UCGCheatManager::SetStat(int32 StatIndex, int32 Value, int32 EmployeeID)
{
    if (StatIndex < 0 || StatIndex >= static_cast<int32>(EEmployeeStatIndex::Count))
	{
		// 표시명 단일 진실 = GetStatDisplayName (UMETA DisplayName 바뀌어도 경고 문구 자동 반영)
		FString Legend;
        for (uint8 i = 0; i < static_cast<uint8>(EEmployeeStatIndex::Count); ++i)
		{
			Legend += FString::Printf(TEXT("%d=%s "), i, *UEmployeeStatsHelper::GetStatDisplayName(i).ToString());
		}
        UE_LOG(LogTemp, Warning, TEXT("[Cheat:SetStat] StatIndex 는 0~%d (%s)"), static_cast<int32>(EEmployeeStatIndex::Count) - 1, *Legend.TrimEnd());
		return;
	}

	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SetStat] GameInstance not found"));
		return;
	}

	UEmployeeManager* EmployeeMgr = GI->GetSubsystem<UEmployeeManager>();
	if (!EmployeeMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SetStat] EmployeeManager not found"));
		return;
	}

	int32 TargetID = (EmployeeID == -1) ? EmployeeMgr->GetSelectedEmployeeID() : EmployeeID;
	if (TargetID == -1)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SetStat] No employee selected. Usage: SetStat [Index] [Value] [EmployeeID]"));
		return;
	}

	FEmployeeInstance* Employee = EmployeeMgr->FindEmployee(TargetID);
	if (!Employee)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SetStat] Employee %d not found"), TargetID);
		return;
	}

	const int32 ClampedValue = FMath::Max(0, Value);
	switch (StatIndex)
	{
	case 0: Employee->Stats.WorkSpeed   = ClampedValue; break;
	case 1: Employee->Stats.CritChance  = ClampedValue; break;
	case 2: Employee->Stats.Composure   = ClampedValue; break;
	case 3: Employee->Stats.ExpGain     = ClampedValue; break;
	case 4: Employee->Stats.Stamina     = ClampedValue; break;
	case 5: Employee->Stats.CritDamage  = ClampedValue; break;
	default: break;
	}

	// 운영 수익 캐시 무효화 훅은 없앴다 — 직원 스탯의 수익 기여가 2026-08-13 폐지돼(구 IncomeBonus → Focus)
	// 어떤 스탯을 바꿔도 요율이 안 변한다. 남은 축(잠재 큐브)은 자기 변경 지점에서 무효화한다.

	UE_LOG(LogTemp, Warning, TEXT("[Cheat:SetStat] %s (ID:%d) %s = %d"),
		*Employee->EmployeeName, TargetID,
		*UEmployeeStatsHelper::GetStatDisplayName(static_cast<uint8>(StatIndex)).ToString(), ClampedValue);
}

void UCGCheatManager::StatStatus(int32 EmployeeID)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:StatStatus] GameInstance not found"));
		return;
	}

	UEmployeeManager* EmployeeMgr = GI->GetSubsystem<UEmployeeManager>();
	if (!EmployeeMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:StatStatus] EmployeeManager not found"));
		return;
	}

	int32 TargetID = (EmployeeID == -1) ? EmployeeMgr->GetSelectedEmployeeID() : EmployeeID;
	if (TargetID == -1)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:StatStatus] No employee selected. Usage: StatStatus [EmployeeID]"));
		return;
	}

	FEmployeeInstance* Employee = EmployeeMgr->FindEmployee(TargetID);
	if (!Employee)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:StatStatus] Employee %d not found"), TargetID);
		return;
	}

	const int32 EnhB = UEmployeeTypeHelper::GetEnhanceStatBonus(Employee->EnhancementLevel);

	UE_LOG(LogTemp, Warning, TEXT(""));
	UE_LOG(LogTemp, Warning, TEXT("========== %s (ID:%d) Lv.%d +%d Stats =========="),
		*Employee->EmployeeName, TargetID, Employee->Level, Employee->EnhancementLevel);

	for (uint8 i = 0; i < 6; ++i)
	{
		const int32 Base = UEmployeeStatsHelper::GetStatValueByIndex(Employee->Stats, i);
		UE_LOG(LogTemp, Warning, TEXT("  %s: %d (+%d) = %d"),
			*UEmployeeStatsHelper::GetStatDisplayName(i).ToString(), Base, EnhB, Base + EnhB);
	}

	UE_LOG(LogTemp, Warning, TEXT("  Overall: %d"), UEmployeeStatsHelper::CalculateOverall(Employee->Stats));
	UE_LOG(LogTemp, Warning, TEXT("==============================================="));
	UE_LOG(LogTemp, Warning, TEXT(""));
}

namespace
{
	// 검수 표본 = 자릿수 구간 × 직능색 × 크리티컬. 한 화면에서 서로 비교할 수 있게 세로로 깐다.
	struct FDamageDemoRow { int64 Amount; int32 Step; bool bCrit; };
	static const FDamageDemoRow DamageDemoRows[] = {
		{          847, 1, false },
		{        12400, 3, false },
		{       283455, 5, false },
		{     45612345, 3, false },
		{         8800, 3, true  },
		{    912341234, 3, true  },
	};
	static TWeakObjectPtr<UScoreOrbContainerWidget> GDamageDemoContainer;
}

void UCGCheatManager::DamageNumberDemo(int32 bFreeze)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	UWorld* W = GetWorld();
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	if (!TableMgr || !PC)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:DamageNumberDemo] TableManager/PlayerController 없음"));
		return;
	}

	TSubclassOf<UUserWidget> OrbClass = TableMgr->GetWidgetClass(EWidgetType::ScoreOrbContainer);
	if (!OrbClass)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:DamageNumberDemo] ScoreOrbContainer 위젯 클래스 미등록"));
		return;
	}

	DamageNumberDemoClear();

	UScoreOrbContainerWidget* Container = CreateWidget<UScoreOrbContainerWidget>(PC, OrbClass);
	if (!Container)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:DamageNumberDemo] 컨테이너 생성 실패"));
		return;
	}
	Container->SetVisibility(ESlateVisibility::HitTestInvisible);
	Container->AddToViewport(9000);   // 검수용이라 HUD 위
	GDamageDemoContainer = Container;

	// 겹침 해소가 끼면 자리가 흔들려 비교가 안 된다 — 행 간격을 넉넉히 떼어 서로 안 만나게 한다.
	FVector2D ViewSize(1920.f, 1080.f);
	if (GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->GetViewportSize(ViewSize);
	}
	const int32 RowCount = UE_ARRAY_COUNT(DamageDemoRows);
	const float Pitch = ViewSize.Y / (RowCount + 1);
	for (int32 i = 0; i < RowCount; ++i)
	{
		const FDamageDemoRow& Row = DamageDemoRows[i];
		Container->SpawnScoreNumber(FVector2D(ViewSize.X * 0.5f, Pitch * (i + 1)),
			Row.Amount, Row.Step, Row.bCrit);
	}

	if (IConsoleVariable* Freeze = IConsoleManager::Get().FindConsoleVariable(TEXT("cg.DamageNumber.Freeze")))
	{
		Freeze->Set(bFreeze != 0 ? 1 : 0, ECVF_SetByConsole);
	}

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:DamageNumberDemo] %d행 표시 (freeze=%d). 해제 = DamageNumberDemoClear"),
		RowCount, bFreeze);
}

void UCGCheatManager::DamageNumberDemoClear()
{
	if (UScoreOrbContainerWidget* Prev = GDamageDemoContainer.Get())
	{
		Prev->RemoveFromParent();
	}
	GDamageDemoContainer.Reset();

	if (IConsoleVariable* Freeze = IConsoleManager::Get().FindConsoleVariable(TEXT("cg.DamageNumber.Freeze")))
	{
		Freeze->Set(0, ECVF_SetByConsole);
	}
}

void UCGCheatManager::SetCrit(float Percent)
{
	UWorld* W = GetWorld();
	UOfficeStageProgressManager* StageMgr = W ? W->GetSubsystem<UOfficeStageProgressManager>() : nullptr;
	if (!StageMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:SetCrit] UOfficeStageProgressManager 없음 (OfficeMap 에서 실행)"));
		return;
	}

	const float Chance01 = (Percent >= 0.f) ? (Percent / 100.f) : -1.f;
	StageMgr->SetCritChanceOverride(Chance01);

	if (Percent >= 0.f)
	{
		const float Applied = FMath::Clamp(Percent, 0.f, 100.f);
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:SetCrit] 크리티컬 확률 = %.0f%% (강제 오버라이드)"), Applied);
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
				FString::Printf(TEXT("[SetCrit] 크리 %.0f%%"), Applied));
		}
	}
	else
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:SetCrit] 크리티컬 확률 오버라이드 해제 (정상 복귀)"));
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green, TEXT("[SetCrit] 정상 복귀"));
		}
	}
}

// ========== 스테이지 관련 ==========

void UCGCheatManager::CompleteStep()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:CompleteStep] World not found"));
		return;
	}

	UOfficeStageProgressManager* StageMgr = World->GetSubsystem<UOfficeStageProgressManager>();
	if (!StageMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:CompleteStep] Not in OfficeMap or StageProgressManager not found"));
		return;
	}

	if (!StageMgr->IsStageInProgress())
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:CompleteStep] No stage in progress"));
		return;
	}

	// 3개 카테고리 각각 MinimumScore 이상 되도록 일괄 보너스 부여
	const FStageProgressData& ProgData = StageMgr->GetProgressData();
	float MaxNeeded = 0.0f;
	for (int32 i = 0; i < 3 && i < ProgData.Steps.Num(); i++)
	{
		float Gap = ProgData.Steps[i].MinimumScore - ProgData.Steps[i].AcquiredScore + 10.0f;
		MaxNeeded = FMath::Max(MaxNeeded, Gap);
	}

	if (MaxNeeded > 0.0f)
	{
		// AddBonusScore는 3개 카테고리 균등 분배이므로 필요분 × 3 지급
		StageMgr->AddBonusScore(MaxNeeded * 3.0f);
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:CompleteStep] Added %.1f bonus score to clear minimum across 3 categories"), MaxNeeded * 3.0f);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:CompleteStep] All 3 categories already meet minimum"));
	}
}

void UCGCheatManager::Stage_FillScores(int32 Percent)
{
	UWorld* World = GetWorld();
	UOfficeStageProgressManager* StageMgr = World ? World->GetSubsystem<UOfficeStageProgressManager>() : nullptr;
	if (!StageMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:Stage_FillScores] Not in OfficeMap or StageProgressManager not found"));
		return;
	}
	if (!StageMgr->IsStageInProgress())
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:Stage_FillScores] No stage in progress"));
		return;
	}
	StageMgr->Debug_FillScores(FMath::Clamp(Percent, 0, 200) / 100.0f);
}

void UCGCheatManager::StageStatus()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:StageStatus] World not found"));
		return;
	}

	UOfficeStageProgressManager* StageMgr = World->GetSubsystem<UOfficeStageProgressManager>();
	if (!StageMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:StageStatus] Not in OfficeMap"));
		return;
	}

	const FStageProgressData& Data = StageMgr->GetProgressData();

	UE_LOG(LogTemp, Warning, TEXT(""));
	UE_LOG(LogTemp, Warning, TEXT("========== Stage Status =========="));
	UE_LOG(LogTemp, Warning, TEXT("  Project: %s (Number: %d)"), *Data.ProjectName, Data.ProjectNumber);
	UE_LOG(LogTemp, Warning, TEXT("  Stage: %d | Step: %d"), Data.StageNumber, Data.CurrentStep);
	for (int32 i = 0; i < 3 && i < Data.Steps.Num(); i++)
	{
		const FStepRoundData& S = Data.Steps[i];
		UE_LOG(LogTemp, Warning, TEXT("  Step %d: %.1f / %.1f (min %.1f)"),
			i + 1, S.AcquiredScore, S.TargetScore, S.MinimumScore);
	}
	UE_LOG(LogTemp, Warning, TEXT("  Time: %.1f sec remaining"), Data.RemainingTime);
	UE_LOG(LogTemp, Warning, TEXT("  Quality: %s (%.2f)"),
		*QualityGradeToAlphabetString(Data.CalculateQualityGrade()),
		Data.CalculateQualityScore());
	UE_LOG(LogTemp, Warning, TEXT("  Timer Running: %s"),
		Data.bIsTimerRunning ? TEXT("YES") : TEXT("NO"));
	UE_LOG(LogTemp, Warning, TEXT("=================================="));
	UE_LOG(LogTemp, Warning, TEXT(""));
}

// ========== 운영 관련 ==========

void UCGCheatManager::SetOpTime(float Seconds)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SetOpTime] GameInstance not found"));
		return;
	}

	int32 BuildingIndex = GI->GetCurrentManagedBuildingIndex();
	if (BuildingIndex == INDEX_NONE)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SetOpTime] No building selected"));
		return;
	}

	UProjectOperationManager* OpMgr = GI->GetSubsystem<UProjectOperationManager>();
	if (!OpMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SetOpTime] ProjectOperationManager not found"));
		return;
	}

	FOperationData* Op = OpMgr->GetOperationByBuildingID(BuildingIndex);
	if (!Op)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SetOpTime] No active operation for building %d"), BuildingIndex);
		return;
	}

	float OldRemaining = Op->RemainingTime;
	float NewRemaining = FMath::Max(Seconds, 0.0f);
	Op->RemainingTime = NewRemaining;
	Op->ElapsedTime = Op->TotalOperationTime - NewRemaining;

	UE_LOG(LogTemp, Warning, TEXT("[Cheat:SetOpTime] Building %d: %.1f sec -> %.1f sec remaining"),
		BuildingIndex, OldRemaining, NewRemaining);
}

void UCGCheatManager::OpStatus()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:OpStatus] GameInstance not found"));
		return;
	}

	UProjectOperationManager* OpMgr = GI->GetSubsystem<UProjectOperationManager>();
	if (!OpMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:OpStatus] ProjectOperationManager not found"));
		return;
	}

	const TArray<FOperationData>& Operations = OpMgr->GetActiveOperations();

	UE_LOG(LogTemp, Warning, TEXT(""));
	UE_LOG(LogTemp, Warning, TEXT("========== Operation Status =========="));
	UE_LOG(LogTemp, Warning, TEXT("  Active Operations: %d"), Operations.Num());

	for (int32 i = 0; i < Operations.Num(); i++)
	{
		const FOperationData& Op = Operations[i];
		UE_LOG(LogTemp, Warning, TEXT("  [%d] %s | Bld:%d | Quality:%s (%.2f)"),
			i, *Op.ProjectName, Op.BuildingID,
			*QualityGradeToAlphabetString(Op.QualityGrade), Op.QualityScore);
		UE_LOG(LogTemp, Warning, TEXT("       Time: %.0f/%.0f sec (%.0f sec left) | Revenue: %.1f/sec | Total: %.0f"),
			Op.ElapsedTime, Op.TotalOperationTime, Op.RemainingTime,
			Op.ActualRevenuePerSecond, Op.TotalRevenueEarned);
	}

	UE_LOG(LogTemp, Warning, TEXT("======================================"));
	UE_LOG(LogTemp, Warning, TEXT(""));
}

void UCGCheatManager::RevenueMax(int64 AmountPerBuilding)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:RevenueMax] GameInstance not found"));
		return;
	}

	UProjectOperationManager* OpMgr = GI->GetSubsystem<UProjectOperationManager>();
	if (!OpMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:RevenueMax] ProjectOperationManager not found"));
		return;
	}

	const int32 Filled = OpMgr->FillAllStoredRevenue(AmountPerBuilding);

	UE_LOG(LogTemp, Warning, TEXT("[Cheat:RevenueMax] %d개 건물 금고 각 %lld원 충전 — 전체수거 버튼으로 대량 수집"), Filled, AmountPerBuilding);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 4.0f, FColor::Green,
			FString::Printf(TEXT("[RevenueMax] %d개 건물 각 %lld원"), Filled, AmountPerBuilding));
	}
}

namespace
{
	/** 치트가 UI 를 띄우려면 이 셋이 다 있어야 한다 — 하나라도 없으면 조용히 실패하지 않고 왜인지 남긴다. */
	bool GetSideContentUIHosts(const TCHAR* Tag, UUIManagerSubsystem*& OutUI, UTableManagerSubsystem*& OutTable,
		USaveLoadManager*& OutSave)
	{
		UCGGameInstance* GI = UCGGameInstance::GetInstance();
		OutUI = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
		OutTable = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
		OutSave = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
		if (!OutUI || !OutUI->GetUIBase() || !OutTable || !OutSave)
		{
			UE_LOG(LogTemp, Warning, TEXT("[Cheat:%s] UI/Table/SaveLoad 매니저 없음"), Tag);
			return false;
		}
		return true;
	}
}

void UCGCheatManager::SideOpenTraining(int32 BuildingIndex)
{
	UUIManagerSubsystem* UIMgr = nullptr;
	UTableManagerSubsystem* TableMgr = nullptr;
	USaveLoadManager* SaveMgr = nullptr;
	if (!GetSideContentUIHosts(TEXT("SideOpenTraining"), UIMgr, TableMgr, SaveMgr)) return;

	const int32 Index = ResolveSideBuilding(BuildingIndex, SaveMgr);
	if (Index == INDEX_NONE)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SideOpenTraining] 보유 건물이 없음"));
		return;
	}

	TSubclassOf<UUserWidget> WidgetClass = TableMgr->GetWidgetClass(EWidgetType::TrainingCenterPanel);
	if (!WidgetClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SideOpenTraining] DT_WidgetClass 에 TrainingCenterPanel 행이 없음"));
		return;
	}

	UCommonActivatableWidget* Pushed = UIMgr->GetUIBase()->PushPromptClass(
		TSubclassOf<UCommonActivatableWidget>(WidgetClass));
	if (UTrainingCenterPanelWidget* Panel = Cast<UTrainingCenterPanelWidget>(Pushed))
	{
		Panel->Configure(Index, SaveMgr->GetBuildingCompanyType(Index));
	}
}

void UCGCheatManager::SideOpenTrip(int32 BuildingIndex)
{
	UUIManagerSubsystem* UIMgr = nullptr;
	UTableManagerSubsystem* TableMgr = nullptr;
	USaveLoadManager* SaveMgr = nullptr;
	if (!GetSideContentUIHosts(TEXT("SideOpenTrip"), UIMgr, TableMgr, SaveMgr)) return;

	const int32 Index = ResolveSideBuilding(BuildingIndex, SaveMgr);
	if (Index == INDEX_NONE)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SideOpenTrip] 보유 건물이 없음"));
		return;
	}

	TSubclassOf<UUserWidget> WidgetClass = TableMgr->GetWidgetClass(EWidgetType::BusinessTripPanel);
	if (!WidgetClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SideOpenTrip] DT_WidgetClass 에 BusinessTripPanel 행이 없음"));
		return;
	}

	UCommonActivatableWidget* Pushed = UIMgr->GetUIBase()->PushPromptClass(
		TSubclassOf<UCommonActivatableWidget>(WidgetClass));
	if (UBusinessTripPanelWidget* Panel = Cast<UBusinessTripPanelWidget>(Pushed))
	{
		Panel->Configure(Index, SaveMgr->GetBuildingCompanyType(Index));
	}
}

void UCGCheatManager::SideSelectTripCard(int32 CardSlot)
{
	// 패널은 카드를 protected 로 들고 있다 — 월드에 살아 있는 카드를 직접 찾는다.
	// TObjectIterator 는 CDO·아키타입까지 내므로 월드 소속으로 가른다.
	TArray<UBusinessTripCardWidget*> Cards;
	for (TObjectIterator<UBusinessTripCardWidget> It; It; ++It)
	{
		UBusinessTripCardWidget* Card = *It;
		if (Card && Card->GetWorld()) { Cards.Add(Card); }
	}
	if (Cards.Num() == 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SideSelectTripCard] 열려 있는 출장 카드가 없음 — SideOpenTrip 먼저"));
		return;
	}

	// 순회 순서는 배치 순서가 아니다 — WBP 트리 이름(Card0/1/2)으로 화면 순서를 되살린다
	Cards.Sort([](const UBusinessTripCardWidget& A, const UBusinessTripCardWidget& B)
	{
		return A.GetName() < B.GetName();
	});

	const int32 Slot = FMath::Clamp(CardSlot, 0, Cards.Num() - 1);
	const FName Key = Cards[Slot]->GetCardKey();
	if (Key.IsNone())
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SideSelectTripCard] %d번 카드에 키가 없음(갱신 중?)"), Slot);
		return;
	}
	Cards[Slot]->OnTripCardClicked.Broadcast(Key);
	UE_LOG(LogTemp, Log, TEXT("[Cheat:SideSelectTripCard] %d번 카드 선택 — %s (총 %d장)"),
		Slot, *Key.ToString(), Cards.Num());
}

int32 UCGCheatManager::ResolveSideBuilding(int32 BuildingIndex, USaveLoadManager* SaveMgr)
{
	if (BuildingIndex >= 0) { return BuildingIndex; }
	if (USaveGame_GameData* SaveData = SaveMgr ? SaveMgr->GetCurrentSaveData() : nullptr)
	{
		for (const TPair<int32, FOfficeSaveData>& Pair : SaveData->GameData.OfficeDataMap)
		{
			return Pair.Key;
		}
	}
	return INDEX_NONE;
}

void UCGCheatManager::SideFillCrew(int32 BuildingIndex, int32 Count)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	UEmployeeManager* EmployeeMgr = GI ? GI->GetSubsystem<UEmployeeManager>() : nullptr;
	USideContentSubsystem* Side = GI ? GI->GetSubsystem<USideContentSubsystem>() : nullptr;
	USaveLoadManager* SaveMgr = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	if (!EmployeeMgr || !Side || !SaveMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SideFillCrew] 매니저 없음"));
		return;
	}

	const int32 Index = ResolveSideBuilding(BuildingIndex, SaveMgr);
	if (Index == INDEX_NONE)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SideFillCrew] 보유 건물이 없음"));
		return;
	}

	int32 Moved = 0;
	for (const FEmployeeInstance& Employee : EmployeeMgr->GetAllEmployees())
	{
		if (Moved >= Count) { break; }
		if (Employee.AssignedBuildingIndex == Index) { continue; }
		if (EmployeeMgr->AssignEmployeeToBuilding(Employee.EmployeeID, Index)) { ++Moved; }
	}

	const int32 Course = Side->GetCurrentCourse(Index);
	UE_LOG(LogTemp, Log, TEXT("[Cheat:SideFillCrew] 건물 %d <- %d명 이동. 배치 전원 %d · 팀 파워 %.0f / 과정 %d 요구 %.0f"),
		Index, Moved, EmployeeMgr->GetEmployeeCountInBuilding(Index), Side->GetTrainingTeamPower(Index),
		Course, Side->GetCourseRequirement(Course));
}

void UCGCheatManager::SideSetTraining(int32 BuildingIndex, int32 CourseBest, int32 Entries)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	USideContentSubsystem* Side = GI ? GI->GetSubsystem<USideContentSubsystem>() : nullptr;
	USaveLoadManager* SaveMgr = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	if (!Side || !SaveMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SideSetTraining] 매니저 없음"));
		return;
	}

	const int32 Index = ResolveSideBuilding(BuildingIndex, SaveMgr);
	if (Index == INDEX_NONE)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SideSetTraining] 보유 건물이 없음"));
		return;
	}

	Side->DebugSetTraining(Index, CourseBest, Entries);
	UE_LOG(LogTemp, Log, TEXT("[Cheat:SideSetTraining] 건물 %d -> 과정 %d · 입장권 %d"),
		Index, Side->GetCurrentCourse(Index), Side->GetTrainingEntries(Index));
}

void UCGCheatManager::SideOpenSkyline()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SideOpenSkyline] GameInstance 없음"));
		return;
	}
	// 메뉴 타일과 같은 전환 — 해금(본사 Lv.2)은 거치지 않는다
	GI->TransitionToLevel(TEXT("SkylineMap"));
}

void UCGCheatManager::SideSetSkyline(const FString& Tower, int32 BestFloor, int32 Entries)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	USideContentSubsystem* Side = GI ? GI->GetSubsystem<USideContentSubsystem>() : nullptr;
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!Side || !TableMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SideSetSkyline] 매니저 없음"));
		return;
	}

	const FName TowerKey(*Tower);
	if (!TableMgr->GetSkylineTower(TowerKey))
	{
		TArray<FString> Keys;
		for (const FName& Key : TableMgr->GetSkylineTowerKeys()) Keys.Add(Key.ToString());
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SideSetSkyline] 탑 '%s' 없음 — 가능한 탑: %s"), *Tower, *FString::Join(Keys, TEXT(", ")));
		return;
	}

	// 상한은 GetSkylineMaxFloor 가 잡는 게 아니라 DT 가 잡는다 — 여기서 자르면 「100 을 넣었는데 99」 가 된다
	Side->DebugSetSkyline(TowerKey, BestFloor, Entries);

	UE_LOG(LogTemp, Log, TEXT("[Cheat:SideSetSkyline] %s 탑 최고 %d층 · 입장권 %d"),
		*Tower, Side->GetSkylineBestFloor(TowerKey), Side->GetSkylineEntries());
}

void UCGCheatManager::SideSkylineWeeklyReset()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	USideContentSubsystem* Side = GI ? GI->GetSubsystem<USideContentSubsystem>() : nullptr;
	if (!Side)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SideSkylineWeeklyReset] 매니저 없음"));
		return;
	}
	Side->DebugResetSkylineWeek();
	UE_LOG(LogTemp, Display, TEXT("[Cheat:SideSkylineWeeklyReset] 모든 탑 기록·첫 돌파 수령 기록 초기화 (입장권 %d 유지)"), Side->GetSkylineEntries());
}

void UCGCheatManager::SideSkylineStressAce(const FString& Tower, int32 Slot, const FString& Name, int32 Points)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	USideContentSubsystem* Side = GI ? GI->GetSubsystem<USideContentSubsystem>() : nullptr;
	UEmployeeManager* EmployeeMgr = GI ? GI->GetSubsystem<UEmployeeManager>() : nullptr;
	if (!Side || !EmployeeMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SideSkylineStressAce] 매니저 없음"));
		return;
	}

	const FName TowerKey(*Tower);
	// 콜라보 타워 칸은 빌딩이라 Slot 이 분야가 아니라 업종 순번이다 — 분야 점수를 쓰면 엉뚱한 칸이 바뀐다
	const UTableManagerSubsystem* Tables = GI->GetSubsystem<UTableManagerSubsystem>();
	const FSkylineTowerRow* TowerRow = Tables ? Tables->GetSkylineTower(TowerKey) : nullptr;
	if (TowerRow && TowerRow->bAllStar)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SideSkylineStressAce] %s 는 빌딩 칸 탑이라 쓸 수 없음 — 업종 탑(Game 등)에 쓰면 콜라보 타워 빌딩 합산도 따라 바뀐다"), *Tower);
		return;
	}
	const FSkylineAce* Target = nullptr;
	const TArray<FSkylineAce> Aces = Side->GetSkylineAces(TowerKey);
	for (const FSkylineAce& Ace : Aces)
	{
		if (Ace.Slot == Slot && !Ace.IsEmpty()) { Target = &Ace; break; }
	}
	FEmployeeInstance* Employee = Target ? EmployeeMgr->FindEmployee(Target->EmployeeID) : nullptr;
	if (!Employee)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:SideSkylineStressAce] %s 탑 %d번 슬롯에 에이스 없음 (슬롯 %d개)"), *Tower, Slot, Aces.Num());
		return;
	}

	if (Name != TEXT("-")) Employee->EmployeeName = Name;
	if (Points > 0)
	{
		if (!Employee->DisciplinePoints.IsValidIndex(Slot)) Employee->DisciplinePoints.SetNumZeroed(Slot + 1);
		Employee->DisciplinePoints[Slot] = Points;
	}
	else
	{
		for (int32& Value : Employee->DisciplinePoints) Value = 0;
	}
	Side->OnSideContentChanged.Broadcast();

	UE_LOG(LogTemp, Log, TEXT("[Cheat:SideSkylineStressAce] %s 탑 슬롯 %d = 직원 %d '%s' 점수 %d → 팀 파워 %.0f"),
		*Tower, Slot, Employee->EmployeeID, *Employee->EmployeeName, Points, Side->GetSkylineTeamPower(TowerKey));
}

void UCGCheatManager::ShowOfflineReport(int32 OfflineHours, int32 bZeroGain, int32 FakeRows)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:ShowOfflineReport] GameInstance not found"));
		return;
	}

	USaveLoadManager* SaveLoadMgr = GI->GetSubsystem<USaveLoadManager>();
	UUIManagerSubsystem* UIMgr = GI->GetSubsystem<UUIManagerSubsystem>();
	if (!SaveLoadMgr || !UIMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:ShowOfflineReport] SaveLoad/UI 매니저 없음"));
		return;
	}

	const int32 Hours = FMath::Clamp(OfflineHours, 1, 24);
	const bool bZero = (bZeroGain != 0);

	// 기본 = 실제 지은 건물만(이름/아이콘 해석). FakeRows>0 일 때만 그 개수까지 가짜 인덱스로 패딩.
	TArray<int32> Indices;
	if (UWorld* World = GetWorld())
	{
		if (UEntityManager* EntityMgr = World->GetSubsystem<UEntityManager>())
		{
			for (ABuildingBaseActor* Building : EntityMgr->GetBuildings())
			{
				if (Building) { Indices.Add(Building->GetBuildingIndex()); }
			}
		}
	}
	const int32 TargetRows = FMath::Clamp(FakeRows, 0, 30);
	for (int32 i = Indices.Num(); i < TargetRows; ++i)
	{
		Indices.Add(9000 + i);  // 실제 건물과 안 겹치는 합성 인덱스 → 행 "건물 N" 폴백(레이아웃/스크롤 테스트)
	}
	if (Indices.Num() == 0)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[Cheat:ShowOfflineReport] 실제 건물 0개 → 빈 모달. 테스트 행은 3번째 인자로: ShowOfflineReport 3 0 8"));
	}

	TArray<FOfflineGainEntry> Entries;
	float Total = 0.0f;
	for (int32 i = 0; i < Indices.Num(); ++i)
	{
		FOfflineGainEntry Entry;
		Entry.BuildingIndex = Indices[i];
		const float BaseRate = 800.0f + i * 520.0f;                        // 원/초 근사(빌딩별 차등)
		Entry.RawGain = BaseRate * Hours * 3600.0f * 0.4f;                 // idle rate 근사
		const bool bHasLoss = (i % 2 == 1);                                // 절반은 금고 초과 손실
		Entry.ActualGain = bZero ? 0.0f : (bHasLoss ? Entry.RawGain * 0.7f : Entry.RawGain);
		Entry.LossByVault = bZero ? Entry.RawGain : (Entry.RawGain - Entry.ActualGain);
		Entry.VaultLevel = i * 3;
		Entry.bLifespanBound = (i % 3 == 2);                               // 일부는 운영 종료 태그
		Entries.Add(Entry);
		Total += Entry.ActualGain;
	}

	// 실제 금고도 같이 채운다 — [모두 수령] 이 진짜 코인을 수거하게(표시 데이터만 주입하면 빈 금고라
	// "수거할 수익 없음" 경고가 뜬다). 금고 내용 = 모달 표시값과 정합: 일반은 ActualGain(적립분),
	// 적립0 변주는 RawGain(만석 잔량 — 히어로 0 vs 수령액은 다를 수 있음, 설계상 정상).
	if (USaveGame_GameData* SaveData = SaveLoadMgr->GetCurrentSaveData())
	{
		for (const FOfflineGainEntry& Entry : Entries)
		{
			FOfficeSaveData& Office = SaveData->GameData.OfficeDataMap.FindOrAdd(Entry.BuildingIndex);
			Office.StoredRevenue = bZero ? Entry.RawGain : Entry.ActualGain;
		}
	}

	const bool bCapReached = (Hours >= 12);
	// 벽돌 줄도 표시 경로를 타게 한다 — 실제 공장 생산율이 아니라 시간에 비례한 더미값.
	// Exec 인자를 늘리면 치트 문서 2종을 같이 갱신해야 하므로 Hours 에서 파생시킨다.
	const int64 FakeBricks = bZero ? 0 : static_cast<int64>(Hours) * 100;
	SaveLoadMgr->DebugSetPendingOfflineReport(Total, Hours * 3600.0f, Entries, bCapReached, FakeBricks);
	UIMgr->TryShowOfflineReport();

	UE_LOG(LogTemp, Warning, TEXT("[Cheat:ShowOfflineReport] %d행, 총 %.0f원, 벽돌 %lld개, %dh, 캡=%s, zero=%s"),
		Entries.Num(), Total, FakeBricks, Hours, bCapReached ? TEXT("Y") : TEXT("N"), bZero ? TEXT("Y") : TEXT("N"));
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 4.0f, FColor::Cyan,
			FString::Printf(TEXT("[ShowOfflineReport] %d행 / %dh / zero=%d"), Entries.Num(), Hours, bZero ? 1 : 0));
	}
}

// ========== 아이템 관련 ==========

void UCGCheatManager::Ticket(int32 Amount, int32 TierValue)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI) return;

	UItemInventoryManager* ItemMgr = GI->GetSubsystem<UItemInventoryManager>();
	if (!ItemMgr) return;

	// Tier: 0=Normal, 1=Advanced, 2=Premium
	EItemType TicketType;
	FString TierName;
	switch (FMath::Clamp(TierValue, 0, 2))
	{
	case 0: TicketType = EItemType::RecruitTicketNormal;   TierName = TEXT("Normal");   break;
	case 1: TicketType = EItemType::RecruitTicketAdvanced;  TierName = TEXT("Advanced");  break;
	case 2: TicketType = EItemType::RecruitTicketPremium;   TierName = TEXT("Premium");   break;
	default: TicketType = EItemType::RecruitTicketNormal;   TierName = TEXT("Normal");   break;
	}

	int32 OldCount = ItemMgr->GetItemCount(TicketType);
	ItemMgr->AddItem(TicketType, Amount);
	int32 NewCount = ItemMgr->GetItemCount(TicketType);

	UE_LOG(LogTemp, Warning, TEXT("[Cheat:Ticket] %s: %d -> %d (+%d)"),
		*TierName, OldCount, NewCount, Amount);
}

void UCGCheatManager::RerunTicket(int32 Amount)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	UItemInventoryManager* ItemMgr = GI ? GI->GetSubsystem<UItemInventoryManager>() : nullptr;
	if (!ItemMgr || Amount <= 0) return;
	const int32 OldCount = ItemMgr->GetItemCount(EItemType::RerunTicket);
	ItemMgr->AddItem(EItemType::RerunTicket, Amount);
	UE_LOG(LogTemp, Warning, TEXT("[Cheat:RerunTicket] %d -> %d (+%d)"),
		OldCount, ItemMgr->GetItemCount(EItemType::RerunTicket), Amount);
}

void UCGCheatManager::TraitTicket(int32 Amount, int32 TierValue)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI) return;

	UItemInventoryManager* ItemMgr = GI->GetSubsystem<UItemInventoryManager>();
	if (!ItemMgr) return;

	if (Amount <= 0) Amount = 30;

	// AddItem 기본 bShouldSave=true → OnItemChanged 브로드캐스트 → 가챠 패널 CTA(보유 수량) 즉시 갱신
	auto GrantOne = [&](EItemType Type, const TCHAR* Label)
	{
		const int32 Old = ItemMgr->GetItemCount(Type);
		ItemMgr->AddItem(Type, Amount);
		const int32 New = ItemMgr->GetItemCount(Type);
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:TraitTicket] %s: %d -> %d (+%d)"), Label, Old, New, Amount);
	};

	// Tier: 0=Normal 만, 1=Advanced 만, 그 외(-1 기본)=둘 다
	const bool bNormal   = (TierValue != 1);
	const bool bAdvanced = (TierValue != 0);

	if (bNormal)   GrantOne(EItemType::BuildingTraitTicketNormal,   TEXT("Normal"));
	if (bAdvanced) GrantOne(EItemType::BuildingTraitTicketAdvanced, TEXT("Advanced"));

	if (GEngine)
	{
		const TCHAR* Scope = (TierValue == 0) ? TEXT("Normal") : (TierValue == 1) ? TEXT("Advanced") : TEXT("Both");
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
			FString::Printf(TEXT("[TraitTicket] +%d (%s)"), Amount, Scope));
	}
}

void UCGCheatManager::SkinTicket(int32 Amount, int32 TierValue)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI) return;

	UItemInventoryManager* ItemMgr = GI->GetSubsystem<UItemInventoryManager>();
	if (!ItemMgr) return;

	if (Amount <= 0) Amount = 30;

	auto GrantOne = [&](EItemType Type, const TCHAR* Label)
	{
		const int32 Old = ItemMgr->GetItemCount(Type);
		ItemMgr->AddItem(Type, Amount);
		const int32 New = ItemMgr->GetItemCount(Type);
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:SkinTicket] %s: %d -> %d (+%d)"), Label, Old, New, Amount);
	};

	// Tier: 0=Normal 만, 1=Advanced 만, 그 외(-1 기본)=둘 다
	const bool bNormal   = (TierValue != 1);
	const bool bAdvanced = (TierValue != 0);

	if (bNormal)   GrantOne(EItemType::SkinTicketNormal,   TEXT("Normal"));
	if (bAdvanced) GrantOne(EItemType::SkinTicketAdvanced, TEXT("Advanced"));

	if (GEngine)
	{
		const TCHAR* Scope = (TierValue == 0) ? TEXT("Normal") : (TierValue == 1) ? TEXT("Advanced") : TEXT("Both");
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
			FString::Printf(TEXT("[SkinTicket] +%d (%s)"), Amount, Scope));
	}
}

void UCGCheatManager::Card(int32 Amount, int32 TierValue)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI) return;

	UItemInventoryManager* ItemMgr = GI->GetSubsystem<UItemInventoryManager>();
	if (!ItemMgr) return;

	if (Amount <= 0) Amount = 20;

	// AddItem 기본 bShouldSave=true → OnItemChanged 브로드캐스트 → 직원창 명함 슬롯 수량/리롤 버튼 즉시 갱신
	auto GrantOne = [&](EItemType Type, const TCHAR* Label)
	{
		const int32 Old = ItemMgr->GetItemCount(Type);
		ItemMgr->AddItem(Type, Amount);
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Card] %s: %d -> %d (+%d)"),
			Label, Old, ItemMgr->GetItemCount(Type), Amount);
	};

	if (TierValue != 1 && TierValue != 2) GrantOne(EItemType::BusinessCardPaper, TEXT("Paper"));
	if (TierValue != 0 && TierValue != 2) GrantOne(EItemType::BusinessCardGold,  TEXT("Gold"));
	if (TierValue != 0 && TierValue != 1) GrantOne(EItemType::BusinessCardBlack, TEXT("Black"));

	if (GEngine)
	{
		const TCHAR* Scope = (TierValue == 0) ? TEXT("Paper") : (TierValue == 1) ? TEXT("Gold")
			: (TierValue == 2) ? TEXT("Black") : TEXT("All");
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
			FString::Printf(TEXT("[Card] +%d (%s)"), Amount, Scope));
	}
}

void UCGCheatManager::LootRoll(FString TableKey, int32 Tier, int32 Count)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:LootRoll] GameInstance not found"));
		return;
	}

	ULaunchLootManagerSubsystem* Loot = GI->GetSubsystem<ULaunchLootManagerSubsystem>();
	if (!Loot)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:LootRoll] LaunchLootManagerSubsystem not found"));
		return;
	}

	for (int32 i = 0; i < Count; ++i)
	{
		Loot->RollLoot(FName(*TableKey), Tier, /*ScaleBasis=*/100000);
	}
	UE_LOG(LogTemp, Warning, TEXT("[Cheat:LootRoll] %s Tier=%d x%d 시뮬 완료 (로그 위 참조)"), *TableKey, Tier, Count);
}

// ========== 건물 관련 ==========

void UCGCheatManager::UnlockSkins(int32 Count)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:UnlockSkins] GameInstance not found"));
		return;
	}

	UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>();
	if (!TableMgr || !SaveMgr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:UnlockSkins] TableManager or SaveLoadManager not found"));
		return;
	}

	USaveGame_GameData* SaveData = SaveMgr->GetCurrentSaveData();
	if (!SaveData)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:UnlockSkins] No save data"));
		return;
	}

	// 전체 스킨 목록 수집
	TArray<FBuildingSkinData> AllSkins;
	for (ELootBoxRarity Rarity : FLootBoxRarityUtility::GetAllRarities())
	{
		AllSkins.Append(TableMgr->GetBuildingSkinsByRarity(Rarity));
	}

	// 이미 보유한 SkinID Set 구축
	TSet<int32> OwnedSkinIDs;
	for (const FBuildingSkinInstance& Owned : SaveData->GameData.OwnedBuildingSkins)
	{
		OwnedSkinIDs.Add(Owned.SkinID);
	}

	// 미보유 스킨 필터링
	TArray<FBuildingSkinData> UnownedSkins;
	for (const FBuildingSkinData& Skin : AllSkins)
	{
		if (!OwnedSkinIDs.Contains(Skin.SkinID))
		{
			UnownedSkins.Add(Skin);
		}
	}

	if (UnownedSkins.Num() == 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Cheat:UnlockSkins] All skins already owned!"));
		return;
	}

	// Fisher-Yates 셔플
	for (int32 i = UnownedSkins.Num() - 1; i > 0; --i)
	{
		int32 j = FMath::RandRange(0, i);
		UnownedSkins.Swap(i, j);
	}

	// Count개 선택 (미보유 수보다 크면 전부)
	int32 ActualCount = FMath::Min(Count, UnownedSkins.Num());

	for (int32 i = 0; i < ActualCount; ++i)
	{
		const FBuildingSkinData& Skin = UnownedSkins[i];
		SaveData->GameData.OwnedBuildingSkins.Add(FBuildingSkinInstance(Skin.SkinID));

		UE_LOG(LogTemp, Warning, TEXT("[Cheat:UnlockSkins] Unlocked: %s (%s) ID:%d"),
			*Skin.DisplayName.ToString(),
			*FLootBoxRarityUtility::GetKoreanName(Skin.Rarity),
			Skin.SkinID);
	}

	UE_LOG(LogTemp, Warning, TEXT("[Cheat:UnlockSkins] Total unlocked: %d / %d requested (Remaining unowned: %d)"),
		ActualCount, Count, UnownedSkins.Num() - ActualCount);
}

void UCGCheatManager::BldDefaultSkins()
{
	UWorld* CurrentWorld = GetWorld();
	UEntityManager* EntityMgr = CurrentWorld ? CurrentWorld->GetSubsystem<UEntityManager>() : nullptr;
	UCGGameInstance* GameInstance = CurrentWorld ? CurrentWorld->GetGameInstance<UCGGameInstance>() : nullptr;
	USaveLoadManager* SaveMgr = GameInstance ? GameInstance->GetSubsystem<USaveLoadManager>() : nullptr;
	if (!EntityMgr || !SaveMgr || !CurrentWorld->GetMapName().Contains(TEXT("MainMap"))
		|| GameInstance->IsVisitMode() || SaveMgr->IsSaveLockedForDevMode())
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:BldDefaultSkins] Requires the player's city with saves enabled"));
		return;
	}

	// 전체 저장에 미확정 배치 좌표가 포함되지 않도록 배치가 끝난 뒤에만 실행한다.
	for (ABuildingBaseActor* Building : EntityMgr->GetBuildings())
	{
		if (IsValid(Building) && (Building->ActorHasTag(TEXT("PlacementMode")) || Building->ActorHasTag(TEXT("Build"))))
		{
			UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:BldDefaultSkins] Finish or cancel building placement before running"));
			return;
		}
	}

	int32 ChangedCount = 0;
	for (ABuildingBaseActor* Building : EntityMgr->GetBuildings())
	{
		if (!IsValid(Building) || !Building->ActorHasTag(TEXT("Building"))
			|| Building->ActorHasTag(TEXT("PlacementMode")) || Building->GetAppliedSkinID() != 100)
		{
			continue;
		}

		const int32 DefaultSkinID = CGBuildingDefaultSkin::FindDefaultSkinID(Building->GetBuildingID());
		if (DefaultSkinID == INDEX_NONE)
		{
			UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:BldDefaultSkins] No default skin for %s; skipped"),
				*Building->GetBuildingID().ToString());
			continue;
		}
		if (DefaultSkinID == 100)
		{
			continue;
		}

		Building->ApplySkin(DefaultSkinID, true);
		if (Building->GetAppliedSkinID() != DefaultSkinID)
		{
			UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:BldDefaultSkins] Failed to apply skin to building %d; stopped"), Building->GetBuildingIndex());
			return;
		}

		// ApplySkin의 저장 호출은 결과를 반환하지 않으므로 캐시가 아닌 디스크를 확인한다.
		const int32 ChangedBuildingIndex = Building->GetBuildingIndex();
		const USaveGame_GameData* DiskSave = Cast<USaveGame_GameData>(
			UGameplayStatics::LoadGameFromSlot(SaveMgr->GetActiveSaveSlotName(), 0));
		const FBuildingEntitySaveData* DiskBuilding = DiskSave ? DiskSave->GameData.Buildings.FindByPredicate(
			[ChangedBuildingIndex](const FBuildingEntitySaveData& Entry) { return Entry.BuildingIndex == ChangedBuildingIndex; }) : nullptr;
		if (!DiskBuilding || DiskBuilding->BuildingData.AppliedSkinID != DefaultSkinID)
		{
			Building->ApplySkin(100, false);
			if (USaveGame_GameData* CachedSave = SaveMgr->GetCurrentSaveData())
			{
				if (FBuildingEntitySaveData* CachedBuilding = CachedSave->GameData.Buildings.FindByPredicate(
					[ChangedBuildingIndex](const FBuildingEntitySaveData& Entry) { return Entry.BuildingIndex == ChangedBuildingIndex; }))
				{
					CachedBuilding->BuildingData.AppliedSkinID = 100;
				}
			}
			UE_LOG(LogCGCheat, Error, TEXT("[Cheat:BldDefaultSkins] Disk verification failed for building %d; restored skin 100 and stopped after %d saved changes"),
				ChangedBuildingIndex, ChangedCount);
			return;
		}
		++ChangedCount;
	}
	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:BldDefaultSkins] Reassigned %d buildings; non-100 skins preserved"), ChangedCount);
}

void UCGCheatManager::BldLightsOn(int32 bOn)
{
	UWorld* W = GetWorld();
	UEntityManager* EntityMgr = W ? W->GetSubsystem<UEntityManager>() : nullptr;
	if (!EntityMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:BldLightsOn] UEntityManager 없음 (MainMap 에서 실행)"));
		return;
	}

	const bool bForce = (bOn != 0);
	ABuildingBaseActor::SetForceWindowLightsOn(bForce);

	// 해제 시 정상 정책(운영 중만 점등) 복원용 — 강제 켜기면 불필요
	UProjectOperationManager* OpMgr = (!bForce && W->GetGameInstance())
		? W->GetGameInstance()->GetSubsystem<UProjectOperationManager>() : nullptr;

	int32 Count = 0;
	for (ABuildingBaseActor* B : EntityMgr->GetBuildings())
	{
		if (!B) { continue; }
		// 강제 켜기면 무조건 true, 해제면 운영 여부로 원복(InGameLayer 정책과 동일)
		const bool bActive = bForce || (OpMgr && OpMgr->HasActiveOperation(B->GetBuildingIndex()));
		B->SetWindowLightActive(bActive);
		++Count;
	}

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:BldLightsOn] force=%s, %d개 건물 조명 %s"),
		bForce ? TEXT("ON") : TEXT("OFF"), Count, bForce ? TEXT("항상 켬 고정") : TEXT("정상(운영 기준) 복원"));
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
			FString::Printf(TEXT("[BldLightsOn] %s (%d개 건물)"), bForce ? TEXT("항상 켬") : TEXT("정상"), Count));
	}
}

// ========== 본사 레벨 관련 ==========

void UCGCheatManager::HQLevelUp()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI) return;

	USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>();
	if (!SaveMgr) return;

	USaveGame_GameData* SaveData = SaveMgr->GetCurrentSaveData();
	if (!SaveData) return;

	int32 OldLevel = SaveData->GameData.HQLevel;
	SaveData->GameData.HQLevel = OldLevel + 1;

	UE_LOG(LogTemp, Warning, TEXT("[Cheat:HQLevelUp] HQ Lv.%d -> Lv.%d (조건 무시)"),
		OldLevel, SaveData->GameData.HQLevel);

	SaveMgr->SaveGameData();
	SaveMgr->OnHQLevelUp.Broadcast(SaveData->GameData.HQLevel);
}

void UCGCheatManager::SetHQLv(int32 Level)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI) return;

	USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>();
	if (!SaveMgr) return;

	USaveGame_GameData* SaveData = SaveMgr->GetCurrentSaveData();
	if (!SaveData) return;

	int32 OldLevel = SaveData->GameData.HQLevel;
	SaveData->GameData.HQLevel = FMath::Max(1, Level);

	UE_LOG(LogTemp, Warning, TEXT("[Cheat:SetHQLv] HQ Lv.%d -> Lv.%d"),
		OldLevel, SaveData->GameData.HQLevel);

	SaveMgr->SaveGameData();
	SaveMgr->OnHQLevelUp.Broadcast(SaveData->GameData.HQLevel);
}

// ========== 채광 (UMineManager) ==========

void UCGCheatManager::MineDebug()
{
	UWorld* W = GetWorld();
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	UMineManager* MineMgr = GI ? GI->GetSubsystem<UMineManager>() : nullptr;
	if (!MineMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:MineDebug] UMineManager 없음"));
		return;
	}

	const UEnum* CountryEnum = StaticEnum<ECountryType>();
	const UEnum* ResourceEnum = StaticEnum<EResourceType>();
	if (!CountryEnum || !ResourceEnum) return;

	int32 PrintedCountries = 0;
	const int32 NumEnums = CountryEnum->NumEnums() - 1;  // _MAX 제외
	for (int32 i = 0; i < NumEnums; ++i)
	{
		const ECountryType Country = static_cast<ECountryType>(CountryEnum->GetValueByIndex(i));
		const TArray<FMineLineState> Lines = MineMgr->GetMineLines(Country);
		if (Lines.Num() == 0) continue;

		const FString CountryStr = CountryEnum->GetNameStringByIndex(i);
		const int64 MaxStorage = MineMgr->GetMaxStorage(Country);
		const int32 RateLv = MineMgr->GetUpgradeLevel(Country, EMineUpgradeType::MiningRate);
		const int32 StorageLv = MineMgr->GetUpgradeLevel(Country, EMineUpgradeType::MiningStorage);

		UE_LOG(LogCGCheat, Warning, TEXT("[Mine %s] RateLv=%d StorageLv=%d MaxStorage=%lld"),
			*CountryStr, RateLv, StorageLv, MaxStorage);

		for (const FMineLineState& Line : Lines)
		{
			const float RatePerMin = MineMgr->GetEffectiveRatePerMinute(Country, Line.Resource);
			const FString ResStr = ResourceEnum->GetNameStringByValue(static_cast<int64>(Line.Resource));
			const float Pct = (MaxStorage > 0) ? 100.0f * static_cast<float>(Line.CurrentQty) / static_cast<float>(MaxStorage) : 0.0f;

			UE_LOG(LogCGCheat, Warning, TEXT("  %s: %lld/%lld (%.1f%%) Rate=%.2f/min Sat=%s"),
				*ResStr, Line.CurrentQty, MaxStorage, Pct, RatePerMin,
				Line.bSaturated ? TEXT("true") : TEXT("false"));
		}
		++PrintedCountries;
	}

	if (PrintedCountries == 0)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:MineDebug] 활성 채광 라인 없음. CountryDetail 채광 탭 진입하면 EnsureCountryLines 자동 호출됨."));
	}

	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Cyan,
			FString::Printf(TEXT("[MineDebug] %d countries logged"), PrintedCountries));
	}
}

void UCGCheatManager::MineFill(const FString& CountryName)
{
	UWorld* W = GetWorld();
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	UMineManager* MineMgr = GI ? GI->GetSubsystem<UMineManager>() : nullptr;
	if (!MineMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:MineFill] UMineManager 없음"));
		return;
	}

	const UEnum* CountryEnum = StaticEnum<ECountryType>();
	const int64 EnumValue = CountryEnum->GetValueByNameString(CountryName);
	if (EnumValue == INDEX_NONE)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:MineFill] Country not found: %s (예: Australia, Canada, Brazil, SouthAfrica, China, Saudi)"), *CountryName);
		return;
	}

	const ECountryType Country = static_cast<ECountryType>(EnumValue);
	MineMgr->EnsureCountryLines(Country);
	MineMgr->DebugFillAllLines(Country);

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:MineFill] %s: 모든 라인 한도까지 채움"), *CountryName);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
			FString::Printf(TEXT("[MineFill] %s filled"), *CountryName));
	}
}

void UCGCheatManager::MineSetLv(const FString& CountryName, const FString& UpgradeName, int32 Level)
{
	UWorld* W = GetWorld();
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	UMineManager* MineMgr = GI ? GI->GetSubsystem<UMineManager>() : nullptr;
	if (!MineMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:MineSetLv] UMineManager 없음"));
		return;
	}

	const UEnum* CountryEnum = StaticEnum<ECountryType>();
	const int64 EnumValue = CountryEnum->GetValueByNameString(CountryName);
	if (EnumValue == INDEX_NONE)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:MineSetLv] Country not found: %s"), *CountryName);
		return;
	}
	const ECountryType Country = static_cast<ECountryType>(EnumValue);

	EMineUpgradeType UpgradeType = EMineUpgradeType::None;
	if (UpgradeName.Equals(TEXT("Rate"), ESearchCase::IgnoreCase) || UpgradeName.Equals(TEXT("MiningRate"), ESearchCase::IgnoreCase))
	{
		UpgradeType = EMineUpgradeType::MiningRate;
	}
	else if (UpgradeName.Equals(TEXT("Storage"), ESearchCase::IgnoreCase) || UpgradeName.Equals(TEXT("MiningStorage"), ESearchCase::IgnoreCase))
	{
		UpgradeType = EMineUpgradeType::MiningStorage;
	}
	else
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:MineSetLv] UpgradeName 인식 불가: %s (Rate / Storage)"), *UpgradeName);
		return;
	}

	const int32 ClampedLevel = FMath::Max(0, Level);
	const int32 CurrentLevel = MineMgr->GetUpgradeLevel(Country, UpgradeType);
	const int32 Delta = ClampedLevel - CurrentLevel;

	if (Delta == 0)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:MineSetLv] 이미 Lv.%d"), ClampedLevel);
		return;
	}

	if (Delta > 0)
	{
		// Up: UpgradeLevelUp 반복 호출 (델리게이트 정상 트리거 + UI 갱신)
		MineMgr->EnsureCountryLines(Country);
		for (int32 i = 0; i < Delta; ++i)
		{
			if (!MineMgr->UpgradeLevelUp(Country, UpgradeType)) break;  // MaxLevel 도달
		}
	}
	else
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:MineSetLv] 레벨 다운은 미지원. 더 낮은 레벨로 가려면 새 세이브 필요."));
	}

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:MineSetLv] %s.%s: Lv.%d -> Lv.%d"),
		*CountryName, *UpgradeName, CurrentLevel, MineMgr->GetUpgradeLevel(Country, UpgradeType));
}

void UCGCheatManager::SeedProducts(int32 NumSlots, int64 MinQty, int64 MaxQty)
{
	UWorld* W = GetWorld();
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	UWorldMapManager* WorldMapMgr = GI ? GI->GetSubsystem<UWorldMapManager>() : nullptr;
	if (!WorldMapMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:SeedProducts] UWorldMapManager 없음 (WorldMap 레벨에서만 동작)"));
		return;
	}

	WorldMapMgr->DebugSeedRandomProducts(NumSlots, MinQty, MaxQty);

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:SeedProducts] %d slots (qty %lld~%lld) 시드 완료"),
		NumSlots, MinQty, MaxQty);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
			FString::Printf(TEXT("[SeedProducts] %d slots seeded"), NumSlots));
	}
}

void UCGCheatManager::SeedTraits(int32 NumKinds, int32 MinQty, int32 MaxQty)
{
	UWorld* W = GetWorld();
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	UBuildingTraitManagerSubsystem* TraitMgr = GI ? GI->GetSubsystem<UBuildingTraitManagerSubsystem>() : nullptr;
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TraitMgr || !TableMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:SeedTraits] Manager 없음"));
		return;
	}

	TArray<FBuildingTraitTableRow> AllTraits = TableMgr->GetAllBuildingTraits();
	if (AllTraits.Num() == 0)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:SeedTraits] DT_BuildingTrait 비어있음"));
		return;
	}

	// 랜덤 N개 선택 (셔플 후 앞에서 NumKinds 만큼)
	const int32 N = FMath::Clamp(NumKinds, 1, AllTraits.Num());
	for (int32 i = AllTraits.Num() - 1; i > 0; --i)
	{
		const int32 j = FMath::RandRange(0, i);
		AllTraits.Swap(i, j);
	}

	int32 TotalGranted = 0;
	for (int32 i = 0; i < N; ++i)
	{
		const int32 Qty = FMath::RandRange(MinQty, MaxQty);
		TraitMgr->GrantTrait(AllTraits[i].TraitID, Qty, false);
		TotalGranted += Qty;
	}

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:SeedTraits] %d종 %d장 시드 완료"), N, TotalGranted);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
			FString::Printf(TEXT("[SeedTraits] %d kinds, %d total seeded"), N, TotalGranted));
	}
}

void UCGCheatManager::TraitEffects(int32 BuildingIndex)
{
	UWorld* W = GetWorld();
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	UBuildingTraitManagerSubsystem* TraitMgr = GI ? GI->GetSubsystem<UBuildingTraitManagerSubsystem>() : nullptr;
	if (!TraitMgr) { UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:TraitEffects] TraitManager 없음")); return; }

	int32 Idx = BuildingIndex;
	if (Idx < 0)
	{
		UCGGameInstance* CGI = Cast<UCGGameInstance>(GI);
		Idx = CGI ? CGI->GetCurrentManagedBuildingIndex() : -1;
	}

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:TraitEffects] Building %d"), Idx);

	const UEnum* TargetEnum = StaticEnum<EBuildingTraitTarget>();
	if (!TargetEnum) return;

	int32 Shown = 0;
	for (int32 i = 0; i < TargetEnum->NumEnums() - 1; ++i)
	{
		const EBuildingTraitTarget T = static_cast<EBuildingTraitTarget>(TargetEnum->GetValueByIndex(i));
		if (T == EBuildingTraitTarget::None) continue;

		const float Pct = TraitMgr->GetAggregatedTraitPercent(Idx, T);
		if (FMath::IsNearlyZero(Pct)) continue;

		UE_LOG(LogCGCheat, Warning, TEXT("  %-16s %+.2f  (factor %.4f)"),
			*GetTraitTargetDisplayName(T).ToString(), Pct, 1.0f + Pct / 100.0f);
		++Shown;
	}
	if (Shown == 0) { UE_LOG(LogCGCheat, Warning, TEXT("  (적용 중인 특성 효과 없음)")); }

	// 전사 적용은 건물 단위가 아니므로 따로 찍는다
	UE_LOG(LogCGCheat, Warning, TEXT("  [전사] 무역 판매가 %+.2f"),
		TraitMgr->GetCompanyWideTraitPercent(EBuildingTraitTarget::TradeValue));
}

void UCGCheatManager::TraitStatus()
{
	UWorld* W = GetWorld();
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	UBuildingTraitManagerSubsystem* TraitMgr = GI ? GI->GetSubsystem<UBuildingTraitManagerSubsystem>() : nullptr;
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TraitMgr || !TableMgr) return;

	const TMap<FName, int32>& Owned = TraitMgr->GetAllOwnedTraits();
	int32 Total = 0;
	for (const auto& Pair : Owned) Total += Pair.Value;

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:TraitStatus] %d종 / %d장"), Owned.Num(), Total);
	for (const TPair<FName, int32>& Pair : Owned)
	{
		FBuildingTraitTableRow Row;
		if (TableMgr->GetBuildingTraitData(Pair.Key, Row))
		{
			UE_LOG(LogCGCheat, Warning, TEXT("  %s (R=%d) x%d"),
				*Row.DisplayName.ToString(), static_cast<int32>(Row.Rarity), Pair.Value);
		}
	}
}

// ========== 사무실 스타터 프리셋 ==========

void UCGCheatManager::ApplyStarterPreset(const FString& PresetRowName)
{
	UWorld* W = GetWorld();
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	UCGGameInstance* CGI = Cast<UCGGameInstance>(GI);
	UOfficeManager* OfficeMgr = W ? W->GetSubsystem<UOfficeManager>() : nullptr;
	USaveLoadManager* SaveMgr = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	USaveGame_GameData* SaveData = SaveMgr ? SaveMgr->GetCurrentSaveData() : nullptr;
	if (!CGI || !OfficeMgr || !SaveData)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:ApplyStarterPreset] OfficeMap에서만 동작"));
		return;
	}

	const int32 BuildingIndex = CGI->GetCurrentManagedBuildingIndex();
	FOfficeSaveData* OfficeData = SaveData->GameData.OfficeDataMap.Find(BuildingIndex);
	if (!OfficeData)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:ApplyStarterPreset] OfficeData 없음 (Building %d)"), BuildingIndex);
		return;
	}

	// 1단계 시드와 동일하게 타일 크기도 프리셋 값으로 반영 (프리뷰 정확성 — 기존 확장 상태는 덮어씀)
	UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	bool bRowFound = false;
	const FOfficeStarterPresetRow PresetRow = TableMgr
		? TableMgr->GetStarterPresetRow(FName(*PresetRowName), bRowFound)
		: FOfficeStarterPresetRow();
	if (bRowFound)
	{
		OfficeData->TileCountX = PresetRow.TileCountX;
		OfficeData->TileCountY = PresetRow.TileCountY;
		OfficeData->StarterTileCountX = PresetRow.TileCountX;
		OfficeData->StarterTileCountY = PresetRow.TileCountY;
	}

	OfficeData->PendingStarterPreset = FName(*PresetRowName);
	if (OfficeMgr->ApplyStarterPresetToData(*OfficeData, CGI->GetCurrentBuildingCompanyType()))
	{
		// 기존 복원기 재실행으로 즉시 반영
		if (AOfficeInterior* Interior = Cast<AOfficeInterior>(
			UGameplayStatics::GetActorOfClass(W, AOfficeInterior::StaticClass())))
		{
			Interior->ApplyOfficeSaveData(*OfficeData);
		}
		OfficeMgr->ApplyOfficeSaveData(*OfficeData);
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:ApplyStarterPreset] %s 적용 완료"), *PresetRowName);
	}
}

void UCGCheatManager::ExportStarterPreset()
{
	UWorld* W = GetWorld();
	UOfficeManager* OfficeMgr = W ? W->GetSubsystem<UOfficeManager>() : nullptr;
	AOfficeInterior* Interior = W ? Cast<AOfficeInterior>(
		UGameplayStatics::GetActorOfClass(W, AOfficeInterior::StaticClass())) : nullptr;
	if (!OfficeMgr || !Interior)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:ExportStarterPreset] OfficeMap에서만 동작"));
		return;
	}

	FTransform Origin = Interior->GetActorTransform();
	Origin.SetScale3D(FVector::OneVector); // 2단계 적용과 동일 기준 (스케일 미반영 상대좌표)
	FString Out = TEXT("\"(");
	bool bFirst = true;
	for (const ADecorationActor* Deco : OfficeMgr->GetPlacedDecorations())
	{
		if (!Deco) continue;
		const FTransform Rel = Deco->GetActorTransform().GetRelativeTransform(Origin);
		const FVector L = Rel.GetLocation();
		if (!bFirst) Out += TEXT(",");
		bFirst = false;
		Out += FString::Printf(TEXT("(DecorationRowName=\"\"%s\"\",Slot=None,RelLocation=(X=%.0f,Y=%.0f,Z=%.0f),YawDeg=%.0f)"),
			*Deco->DecorationCardTableRowName.ToString(), L.X, L.Y, L.Z, Rel.Rotator().Yaw);
	}
	Out += TEXT(")\"");

	const FString Path = FPaths::ProjectSavedDir() / TEXT("StarterPresetExport.txt");
	FFileHelper::SaveStringToFile(Out, *Path);
	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:ExportStarterPreset] %d개 -> %s"),
		OfficeMgr->GetPlacedDecorations().Num(), *Path);
}

// ========== 카메라 각도 (OfficeMap 전용) ==========

void UCGCheatManager::CamPreset(int32 Index)
{
	APlayerController* PC = GetOuterAPlayerController();
	AOfficeCameraPawn* Pawn = PC ? Cast<AOfficeCameraPawn>(PC->GetPawn()) : nullptr;
	if (!Pawn)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:CamPreset] OfficeMap에서만 동작 (possess Pawn != OfficeCameraPawn)"));
		return;
	}

	// FOV는 40/30 고정 — 피치만 비교하도록
	float InP, OutP;
	FString Name;
	switch (Index)
	{
	case 0: InP = -32.f; OutP = -48.f; Name = TEXT("Cozy(~-38)");        break;
	case 1: InP = -40.f; OutP = -52.f; Name = TEXT("Balanced(~-45)");    break;
	case 2: InP = -48.f; OutP = -60.f; Name = TEXT("TopDown(~-53)");     break;
	case 3: InP = -56.f; OutP = -66.f; Name = TEXT("HardTopDown(~-60)"); break;
	default:
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:CamPreset] Index는 0~3 (0코지 1밸런스 2탑다운 3하드탑다운)"));
		return;
	}

	Pawn->ApplyCameraBand(InP, OutP, 40.f, 30.f);
	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:CamPreset] %d -> %s (FOV 40/30 고정)"), Index, *Name);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 4.0f, FColor::Cyan,
			FString::Printf(TEXT("CamPreset %d: %s"), Index, *Name));
	}
}

void UCGCheatManager::CamBand(float InPitch, float OutPitch, float InFOV, float OutFOV)
{
	APlayerController* PC = GetOuterAPlayerController();
	AOfficeCameraPawn* Pawn = PC ? Cast<AOfficeCameraPawn>(PC->GetPawn()) : nullptr;
	if (!Pawn)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:CamBand] OfficeMap에서만 동작"));
		return;
	}

	Pawn->ApplyCameraBand(InPitch, OutPitch, InFOV, OutFOV);
	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:CamBand] Pitch %.0f/%.0f  FOV %.0f/%.0f"), InPitch, OutPitch, InFOV, OutFOV);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 4.0f, FColor::Cyan,
			FString::Printf(TEXT("CamBand P %.0f/%.0f F %.0f/%.0f"), InPitch, OutPitch, InFOV, OutFOV));
	}
}

void UCGCheatManager::CamPose()
{
	APlayerController* PC = GetOuterAPlayerController();
	AOfficeCameraPawn* Pawn = PC ? Cast<AOfficeCameraPawn>(PC->GetPawn()) : nullptr;
	if (!Pawn)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:CamPose] OfficeMap에서 possess한 OfficeCameraPawn이 필요함"));
		return;
	}

	int32 InteriorCount = 0;
	AOfficeInterior* Interior = nullptr;
	for (TActorIterator<AOfficeInterior> InteriorIt(Pawn->GetWorld()); InteriorIt; ++InteriorIt)
	{
		++InteriorCount;
		Interior = InteriorCount == 1 ? *InteriorIt : nullptr;
	}
	if (InteriorCount != 1 || !IsValid(Interior))
	{
		UE_LOG(
			LogCGCheat,
			Warning,
			TEXT("[Cheat:CamPose] 유효한 OfficeInterior가 정확히 하나여야 함 (현재 %d)"),
			InteriorCount);
		return;
	}

	int32 ViewportWidth = 0;
	int32 ViewportHeight = 0;
	PC->GetViewportSize(ViewportWidth, ViewportHeight);
	if (ViewportWidth <= 0 || ViewportHeight <= 0)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:CamPose] 유효한 viewport가 필요함"));
		return;
	}

	FString PoseLine;
	if (!Pawn->TryBuildCameraPoseLog(Interior, FIntPoint(ViewportWidth, ViewportHeight), PoseLine))
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:CamPose] 현재 카메라 포즈를 기록할 수 없음"));
		return;
	}

	UE_LOG(LogCGCheat, Warning, TEXT("%s"), *PoseLine);
}

// ========== 튜토리얼 (미션 점프) ==========

void UCGCheatManager::SkipToMission(const FString& MissionRowName)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:SkipToMission] GameInstance not found"));
		return;
	}

	UMissionManagerSubsystem* MissionMgr = GI->GetSubsystem<UMissionManagerSubsystem>();
	if (!MissionMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:SkipToMission] MissionManager not found"));
		return;
	}

	// 점프 + 선행상태 시드 + 가이드 재구축 (RowName 없으면 매니저가 loud-fail 로그)
	MissionMgr->DevJumpToMission(FName(*MissionRowName));

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:SkipToMission] → %s"), *MissionRowName);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Cyan,
			FString::Printf(TEXT("[Cheat] SkipToMission: %s"), *MissionRowName));
	}
}

void UCGCheatManager::ResetTutorial()
{
	// 세이브+초상화 삭제 — 다음 Play(Stop 후 재시작)에서 깨끗한 신규게임 = M1부터. 자원 시드 없음(M1 노가다 정상).
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	USaveLoadManager* SaveMgr = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr;
	if (!SaveMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:ResetTutorial] SaveLoadManager not found"));
		return;
	}

	SaveMgr->WipeAllSaveData();
	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:ResetTutorial] 세이브 삭제 — Stop 후 다시 Play 하면 M1부터"));
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 6.0f, FColor::Cyan, TEXT("[Cheat] ResetTutorial: 세이브 삭제됨 — Stop 후 다시 Play"));
	}
}

// ========== 미션판 (UGoalBoardSubsystem) ==========

// ========== 개발자 모드 ==========

void UCGCheatManager::DevMode()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:DevMode] GameInstance not found"));
		return;
	}

	USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>();
	UMissionManagerSubsystem* MissionMgr = GI->GetSubsystem<UMissionManagerSubsystem>();
	if (!SaveMgr || !MissionMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:DevMode] SaveLoadManager / MissionManager not found"));
		return;
	}

	// 봉인이 먼저다 — 아래 단계들이 저장을 부르므로, 순서가 뒤집히면 치트 상태가 디스크에 박힌다.
	SaveMgr->LockSavesForDevMode();
	MissionMgr->ApplyDevModeCheat();

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:DevMode] 튜토리얼 종료 + 미션판 언락 + 자원 Rich + HQ20. 이 세션은 저장되지 않는다."));
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 8.0f, FColor::Yellow,
			TEXT("[Cheat] DevMode ON - 저장 봉인됨 (재시작하면 전부 사라짐)"));
	}
}

void UCGCheatManager::UnlockGoalBoard()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:UnlockGoalBoard] GameInstance not found"));
		return;
	}

	UGoalBoardSubsystem* GoalMgr = GI->GetSubsystem<UGoalBoardSubsystem>();
	if (!GoalMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:UnlockGoalBoard] GoalBoardSubsystem not found"));
		return;
	}

	// UnlockBoard 는 이미 언락이면 조용히 반환 — 어느 쪽이었는지 로그로 구분
	const bool bWasUnlocked = GoalMgr->IsUnlocked();
	GoalMgr->UnlockBoard();

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:UnlockGoalBoard] %s"),
		bWasUnlocked ? TEXT("이미 언락 상태 — 변화 없음") : TEXT("언락 + 전수 재평가 + 저장"));
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Cyan,
			bWasUnlocked ? TEXT("[Cheat] UnlockGoalBoard: 이미 언락됨") : TEXT("[Cheat] UnlockGoalBoard: 미션판 언락"));
	}
}

void UCGCheatManager::CompleteGoal(const FString& GoalRowName)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:CompleteGoal] GameInstance not found"));
		return;
	}

	UGoalBoardSubsystem* GoalMgr = GI->GetSubsystem<UGoalBoardSubsystem>();
	UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	if (!GoalMgr || !TableMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:CompleteGoal] GoalBoardSubsystem/TableManager not found"));
		return;
	}

	// 백엔드는 없는 RowName 을 조용히 무시하므로 여기서 먼저 걸러 유효 목록을 찍는다
	const FName GoalID(*GoalRowName);
	FGoalTable Row;
	if (!TableMgr->GetGoalData(GoalID, Row))
	{
		FString ValidIDs;
		for (const auto& Pair : TableMgr->GetAllGoalData())
		{
			if (!ValidIDs.IsEmpty())
			{
				ValidIDs += TEXT(", ");
			}
			ValidIDs += Pair.Key.ToString();
		}
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:CompleteGoal] DT_Goal 에 없는 RowName: %s (가능: %s)"), *GoalRowName, *ValidIDs);
		return;
	}

	GoalMgr->DevCompleteGoal(GoalID);

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:CompleteGoal] %s 충족 처리 — 수령은 미션판에서%s"), *GoalRowName,
		GoalMgr->IsUnlocked() ? TEXT("") : TEXT(" (보드가 아직 잠김 — UnlockGoalBoard 먼저)"));
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Cyan,
			FString::Printf(TEXT("[Cheat] CompleteGoal: %s"), *GoalRowName));
	}
}

void UCGCheatManager::ResetGoals()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:ResetGoals] GameInstance not found"));
		return;
	}

	UGoalBoardSubsystem* GoalMgr = GI->GetSubsystem<UGoalBoardSubsystem>();
	if (!GoalMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:ResetGoals] GoalBoardSubsystem not found"));
		return;
	}

	GoalMgr->DevResetGoals();

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:ResetGoals] 미션판 초기화 — 언락/충족/수령 전부 리셋 + 저장"));
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Cyan, TEXT("[Cheat] ResetGoals: 미션판 초기화"));
	}
}

void UCGCheatManager::ResetPanelIntro()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:ResetPanelIntro] GameInstance not found"));
		return;
	}

	UPanelIntroSubsystem* IntroMgr = GI->GetSubsystem<UPanelIntroSubsystem>();
	if (!IntroMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:ResetPanelIntro] PanelIntroSubsystem not found"));
		return;
	}

	IntroMgr->ResetAll();

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:ResetPanelIntro] 패널 최초 진입 안내 초기화 — 다음 오픈부터 다시 재생 + 저장"));
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Cyan, TEXT("[Cheat] ResetPanelIntro: 최초 진입 안내 초기화"));
	}
}

// ========== 시간대 / 낮밤 (ATimeCycleManager) ==========

ATimeCycleManager* UCGCheatManager::GetTimeCycleManager() const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	ATimeCycleManager* Mgr = Cast<ATimeCycleManager>(
		UGameplayStatics::GetActorOfClass(World, ATimeCycleManager::StaticClass()));

	if (!Mgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Time] TimeCycleManager 없음 (현재 맵에 배치되지 않음)"));
	}
	return Mgr;
}

void UCGCheatManager::Day()
{
	SetTime(12, 0);
}

void UCGCheatManager::Night()
{
	SetTime(0, 0);
}

namespace
{
	// 노을 정점 시각을 하늘에서 파생한다. 상수로 박으면 맵마다 틀린다 —
	// MainMap(황혼 2h, 꼬리 0)은 18:00, WP_Office(황혼 3h, 꼬리 1.5h)는 19:00 이 정점이다.
	bool TryGetCheatTwilightHour(const UWorld* World, bool bDawn, float& OutHour)
	{
		if (!World) { return false; }
		ATimeCycleSky* Sky = Cast<ATimeCycleSky>(
			UGameplayStatics::GetActorOfClass(const_cast<UWorld*>(World), ATimeCycleSky::StaticClass()));
		if (!Sky) { return false; }
		OutHour = Sky->GetTwilightApexHour(bDawn);
		return FMath::IsFinite(OutHour);
	}
}

void UCGCheatManager::Dusk()
{
	float ApexHour = 0.0f;
	if (!TryGetCheatTwilightHour(GetWorld(), /*bDawn*/ false, ApexHour))
	{
		// 하늘이 없으면 노을 폭을 모른다 — 시계의 일몰로 폴백하고 그 사실을 남긴다.
		ATimeCycleManager* Mgr = GetTimeCycleManager();
		if (!Mgr) { return; }
		const FTimeCycleCode SetCode = Mgr->GetSunSetTime();
		UE_LOG(LogCGCheat, Warning,
			TEXT("[Cheat:Dusk] TimeCycleSky 없음 — 노을 정점 대신 일몰 %02d:%02d 로 폴백"),
			SetCode.Hours, SetCode.Minutes);
		SetTime(SetCode.Hours, SetCode.Minutes);
		return;
	}
	const int32 Hour = FMath::FloorToInt32(ApexHour);
	SetTime(Hour, FMath::RoundToInt32((ApexHour - Hour) * 60.0f));
}

void UCGCheatManager::Dawn()
{
	float ApexHour = 0.0f;
	if (!TryGetCheatTwilightHour(GetWorld(), /*bDawn*/ true, ApexHour))
	{
		ATimeCycleManager* Mgr = GetTimeCycleManager();
		if (!Mgr) { return; }
		const FTimeCycleCode RiseCode = Mgr->GetSunRiseTime();
		UE_LOG(LogCGCheat, Warning,
			TEXT("[Cheat:Dawn] TimeCycleSky 없음 — 노을 정점 대신 일출 %02d:%02d 로 폴백"),
			RiseCode.Hours, RiseCode.Minutes);
		SetTime(RiseCode.Hours, RiseCode.Minutes);
		return;
	}
	const int32 Hour = FMath::FloorToInt32(ApexHour);
	SetTime(Hour, FMath::RoundToInt32((ApexHour - Hour) * 60.0f));
}

void UCGCheatManager::SetTime(int32 Hour, int32 Minute)
{
	ATimeCycleManager* Mgr = GetTimeCycleManager();
	if (!Mgr)
	{
		return;
	}

	FTimeCycleCode NewTime;
	NewTime.Hours = FMath::Clamp(Hour, 0, 23);
	NewTime.Minutes = FMath::Clamp(Minute, 0, 59);
	NewTime.Seconds = 0;

	// 시간 세팅 후 사이클 정지 → 해당 시각의 낮/밤 룩으로 고정
	Mgr->SetCurrentTime(NewTime);
	Mgr->PauseCycle();

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:SetTime] %02d:%02d 고정 (사이클 정지)"),
		NewTime.Hours, NewTime.Minutes);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 4.0f, FColor::Yellow,
			FString::Printf(TEXT("[Time] %02d:%02d 고정"), NewTime.Hours, NewTime.Minutes));
	}
}

void UCGCheatManager::TimeResume()
{
	ATimeCycleManager* Mgr = GetTimeCycleManager();
	if (!Mgr)
	{
		return;
	}

	Mgr->StartCycle();

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:TimeResume] 시간 사이클 재개 (고정 해제)"));
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 4.0f, FColor::Green, TEXT("[Time] 사이클 재개"));
	}
}

void UCGCheatManager::CityMapParity()
{
	UWorld* CurrentWorld = GetWorld();
	UCityMapSubsystem* CityMap = CurrentWorld ? CurrentWorld->GetSubsystem<UCityMapSubsystem>() : nullptr;
	if (!CityMap || !CityMap->IsActive())
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[CityMapParity] 도시 지도가 활성 상태가 아닙니다"));
		return;
	}

	TArray<FString> Mismatches;
	CityMap->DebugVerifyParity(Mismatches);
	for (const FString& Mismatch : Mismatches)
	{
		UE_LOG(LogCGCheat, Error, TEXT("[CityMapParity] %s"), *Mismatch);
	}
	UE_LOG(LogCGCheat, Warning, TEXT("[CityMapParity] 불일치 %d건"), Mismatches.Num());
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f,
			Mismatches.IsEmpty() ? FColor::Green : FColor::Red,
			FString::Printf(TEXT("[CityMapParity] 불일치 %d건"), Mismatches.Num()));
	}
}

// ========== 도시 회사 인수 (UCityAcquisitionManager) ==========

void UCGCheatManager::Acq_Buy(int32 Key)
{
	if (UWorld* W = GetWorld())
		if (UCityAcquisitionManager* M = W->GetSubsystem<UCityAcquisitionManager>())
		{ const bool b = M->Acquire(Key); UE_LOG(LogTemp, Warning, TEXT("[Acq] Buy %d -> %d"), Key, b ? 1 : 0); }
}

void UCGCheatManager::Acq_State(int32 Key)
{
	if (UWorld* W = GetWorld())
		if (UCityAcquisitionManager* M = W->GetSubsystem<UCityAcquisitionManager>())
		{ UE_LOG(LogTemp, Warning, TEXT("[Acq] State %d = %d"), Key, (int32)M->GetState(Key)); }
}

void UCGCheatManager::Acq_Show(int32 Key)
{
	if (UWorld* W = GetWorld())
		if (UCityAcquisitionManager* M = W->GetSubsystem<UCityAcquisitionManager>())
		{ M->OnCompanyClicked(Key); UE_LOG(LogTemp, Warning, TEXT("[Acq] Show %d (state %d)"), Key, (int32)M->GetState(Key)); }
}

void UCGCheatManager::Acq_Demolish(int32 Key)
{
	if (UWorld* W = GetWorld())
		if (UCityAcquisitionManager* M = W->GetSubsystem<UCityAcquisitionManager>())
		{ M->Demolish(Key); UE_LOG(LogTemp, Warning, TEXT("[Acq] Demolish %d (state now %d)"), Key, (int32)M->GetState(Key)); }
}

void UCGCheatManager::Acq_FillPot(int32 Key, int32 Pct)
{
	if (UWorld* W = GetWorld())
		if (UCityAcquisitionManager* M = W->GetSubsystem<UCityAcquisitionManager>())
		{ M->DebugFillPot(Key, Pct); UE_LOG(LogTemp, Warning, TEXT("[Acq] FillPot %d -> pot=%lld"), Key, M->GetPotAmount(Key)); }
}

void UCGCheatManager::Acq_ClearAll()
{
	UWorld* W = GetWorld();
	UCityAcquisitionManager* M = W ? W->GetSubsystem<UCityAcquisitionManager>() : nullptr;
	if (!M)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Acq_ClearAll] UCityAcquisitionManager 없음 (MainMap 에서 실행)"));
		return;
	}

	const int32 Count = M->DebugClearAllCompanies();
	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Acq_ClearAll] %d개 회사 Cleared 처리 (건물 숨김 + 부지 구매 가능) — 땅까지 접수하려면 Plot_OwnAll"), Count);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
			FString::Printf(TEXT("[Acq_ClearAll] %d개 회사 정리됨"), Count));
	}
}

// ========== 도시 부지 (USpawnManager / ACityPlotActor) ==========

void UCGCheatManager::Plot_OwnAll()
{
	UWorld* W = GetWorld();
	USpawnManager* SpawnMgr = W ? W->GetSubsystem<USpawnManager>() : nullptr;
	if (!SpawnMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Plot_OwnAll] USpawnManager 없음 (MainMap 에서 실행)"));
		return;
	}

	const int32 Count = SpawnMgr->DebugOwnAllPlots();

	// 소유 상태 영속화 + 가격 배지 재평가 (모두 소유 → 배지 사라짐). GatherOwnedPlotIds 가 IsOwned() 부지를 직렬화.
	if (UCGGameInstance* GI = UCGGameInstance::GetInstance())
	{
		if (USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>())
		{
			SaveMgr->SaveGameData();
		}
		if (UUIManagerSubsystem* UIM = GI->GetSubsystem<UUIManagerSubsystem>())
		{
			if (UInGameLayerWidget* InGameLayer = UIM->GetInGameLayer())
			{
				InGameLayer->RefreshPlotPriceBadges();
			}
		}
	}

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Plot_OwnAll] %d개 부지 소유 전환 + 저장"), Count);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
			FString::Printf(TEXT("[Plot_OwnAll] %d개 부지 인수됨"), Count));
	}
}

// ========== 벽돌공장 (ABrickFactory) ==========

void UCGCheatManager::FactoryMax(int32 AmountLevel, float SpeedSeconds)
{
	UWorld* World = GetWorld();
	if (!World) return;

	UTableManagerSubsystem* TableMgr = World->GetGameInstance()
		? World->GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr;

	// DT(FFactoryUpgradeDefinition)에 MaxLevel 있으면 그 값(단일 진실 원천), 없으면 코드 폴백.
	auto MaxLevelFor = [&](EFactoryUpgradeType Type) -> int32
	{
		FFactoryUpgradeDefinition Def;
		if (TableMgr && TableMgr->GetFactoryUpgradeDefinition(Type, Def) && Def.MaxLevel > 0)
		{
			return Def.MaxLevel;
		}
		return FFactoryUpgradeConfig::GetMaxLevel(Type);
	};

	const int32 SpeedMax = MaxLevelFor(EFactoryUpgradeType::HoldProductionSpeed);
	const int32 AmountMax = MaxLevelFor(EFactoryUpgradeType::HoldProductionAmount);
	const int32 TargetAmount = (AmountLevel > 0) ? FMath::Min(AmountLevel, AmountMax) : AmountMax;

	TArray<AActor*> Factories;
	UGameplayStatics::GetAllActorsOfClass(World, ABrickFactory::StaticClass(), Factories);

	int32 Count = 0;
	for (AActor* Actor : Factories)
	{
		ABrickFactory* Factory = Cast<ABrickFactory>(Actor);
		if (!Factory) continue;

		// GetFactoryData() 복사본의 레벨만 갈아끼우고 SetFactoryData() 로 되돌리면
		// 내부 UpdateProductionValues() 가 CurrentValue(실효 간격/개수)를 재계산한다.
		// 자동수집(AutoCollection/Capacity)은 의도적으로 안 건드림 — 0.001초 틱 알림이 트레일러 컷을 망침.
		FFactorySaveData Data = Factory->GetFactoryData();
		if (FFactoryUpgradeData* Speed = Data.UpgradeData.Find(EFactoryUpgradeType::HoldProductionSpeed))
		{
			Speed->Level = SpeedMax;
		}
		if (FFactoryUpgradeData* Amount = Data.UpgradeData.Find(EFactoryUpgradeType::HoldProductionAmount))
		{
			Amount->Level = TargetAmount;
		}
		Factory->SetFactoryData(Data);

		// SpeedSeconds>0 이면 곡선 대신 그 초를 버스트 간격으로 오버라이드 (라이브 튜닝). ≤0 이면 곡선값 사용.
		Factory->TrailerSpawnIntervalOverride = (SpeedSeconds > 0.0f) ? SpeedSeconds : -1.0f;
		++Count;

		const float EffInterval = (SpeedSeconds > 0.0f)
			? SpeedSeconds
			: Factory->GetUpgradeValue(EFactoryUpgradeType::HoldProductionSpeed);

		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:FactoryMax] %s -> 버스트 간격 %.3fs (%s) 개수 L%d(%.0f개/버스트)"),
			*Factory->GetName(), EffInterval,
			(SpeedSeconds > 0.0f) ? TEXT("오버라이드") : TEXT("곡선 만렙"),
			TargetAmount,
			Factory->GetUpgradeValue(EFactoryUpgradeType::HoldProductionAmount));
	}

	if (Count == 0)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:FactoryMax] 이 맵에 벽돌공장(ABrickFactory) 없음 — 공장이 배치된 맵에서 실행"));
	}
	if (GEngine)
	{
		const float ShownInterval = (SpeedSeconds > 0.0f)
			? SpeedSeconds
			: FFactoryUpgradeConfig::CalculateUpgradeValue(EFactoryUpgradeType::HoldProductionSpeed, SpeedMax);
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
			FString::Printf(TEXT("[FactoryMax] 공장 %d개 (간격 %.3fs / 개수 L%d) — 공장 홀드하면 우수수"),
				Count, ShownInterval, TargetAmount));
	}
}

void UCGCheatManager::UnlockFactoryAuto()
{
	UWorld* World = GetWorld();
	if (!World) return;

	TArray<AActor*> Factories;
	UGameplayStatics::GetAllActorsOfClass(World, ABrickFactory::StaticClass(), Factories);

	int32 UnlockedCount = 0;
	int32 AlreadyCount = 0;
	for (AActor* Actor : Factories)
	{
		ABrickFactory* Factory = Cast<ABrickFactory>(Actor);
		if (!Factory) continue;

		if (Factory->IsAutoCollectionUnlocked())
		{
			++AlreadyCount;
			continue;
		}

		Factory->UnlockAutoCollection();
		++UnlockedCount;

		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:UnlockFactoryAuto] %s -> 자동 수집 해금 (인부 %.0f명 / 누적 %.0f분)"),
			*Factory->GetName(),
			Factory->GetUpgradeValue(EFactoryUpgradeType::LaborerCount),
			Factory->GetUpgradeValue(EFactoryUpgradeType::AutoCollectionCapacity));
	}

	if (Factories.Num() == 0)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:UnlockFactoryAuto] 이 맵에 벽돌공장(ABrickFactory) 없음 — 공장이 배치된 맵에서 실행"));
	}

	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
			FString::Printf(TEXT("[UnlockFactoryAuto] 해금 %d개 (이미 해금 %d개) — 공장 패널에서 확인"),
				UnlockedCount, AlreadyCount));
	}
}

// ========== UI 디버그 (UIBase 스택 / 입력모드) ==========

void UCGCheatManager::CG_DumpUI()
{
	APlayerController* PC = GetOuterAPlayerController();
	UGameInstance* GI = PC ? PC->GetGameInstance() : nullptr;
	UUIManagerSubsystem* UIManager = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	UUIBase* UIBase = UIManager ? UIManager->GetUIBase() : nullptr;
	if (!UIBase)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[CG_DumpUI] UIBase 없음 — UI 레이어가 안 뜬 맵"));
		return;
	}

	UIBase->DebugPrintStackContents();

	// CommonUI ActionRouter 는 프로젝트 EInputMode 와 별개의 게이트 — Menu 잔류 시 게임 입력 전면 차단됨
	// (ECommonInputMode 의 StaticEnum 은 CommonInput 모듈 export 라 미링크 — 3값이라 수동 매핑)
	FString RouterInfo = TEXT("Router=?");
	if (ULocalPlayer* LP = PC->GetLocalPlayer())
	{
		if (UCommonUIActionRouterBase* Router = LP->GetSubsystem<UCommonUIActionRouterBase>())
		{
			const ECommonInputMode RouterMode = Router->GetActiveInputMode();
			const TCHAR* RouterModeName =
				RouterMode == ECommonInputMode::Menu ? TEXT("Menu") :
				RouterMode == ECommonInputMode::Game ? TEXT("Game") : TEXT("All");
			RouterInfo = FString::Printf(TEXT("Router=%s GameInput=%s"),
				RouterModeName, Router->CanProcessNormalGameInput() ? TEXT("OK") : TEXT("BLOCKED"));
		}
	}

	if (AMainMapPlayerController* MainPC = Cast<AMainMapPlayerController>(PC))
	{
		const FString ModeName = StaticEnum<EInputMode>()->GetNameStringByValue((int64)MainPC->GetCurrentInputMode());
		UE_LOG(LogCGCheat, Warning, TEXT("[CG_DumpUI] InputMode=%s %s"), *ModeName, *RouterInfo);
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 8.0f, FColor::Cyan,
				FString::Printf(TEXT("[CG_DumpUI] InputMode=%s %s | Main=%d Prompt=%d Bottom=%d (상세는 Output Log)"),
					*ModeName, *RouterInfo, UIBase->GetMainStackCount(), UIBase->GetPromptStackCount(), UIBase->GetBottomStackCount()));
		}
	}
}

namespace
{
	// 쇼플래그는 종류 단위라 "하늘돔만/바다판만" 을 못 가른다 — 이름 부분일치로 프리미티브를 직접 끈다(실기기 GPU 비용 귀속).
	int32 SetPrimitiveVisibilityByName(UWorld* World, const FString& Needle, bool bVisible)
	{
		int32 Count = 0;
		if (!World || Needle.IsEmpty()) { return Count; }
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			const bool bActorMatch = It->GetName().Contains(Needle) || It->GetClass()->GetName().Contains(Needle);
			for (UActorComponent* Comp : It->GetComponents())
			{
				UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Comp);
				if (!Prim) { continue; }
				const UStaticMeshComponent* SMC = Cast<UStaticMeshComponent>(Prim);
				const bool bMeshMatch = SMC && SMC->GetStaticMesh() && SMC->GetStaticMesh()->GetName().Contains(Needle);
				if (bActorMatch || bMeshMatch)
				{
					Prim->SetVisibility(bVisible, false);
					++Count;
				}
			}
		}
		return Count;
	}
}

void UCGCheatManager::CG_HideMesh(const FString& NameSubstring)
{
	const int32 Count = SetPrimitiveVisibilityByName(GetWorld(), NameSubstring, false);
	UE_LOG(LogCGCheat, Warning, TEXT("[CG_HideMesh] '%s' 부분일치 프리미티브 %d개 숨김"), *NameSubstring, Count);
}

void UCGCheatManager::CG_ShowMesh(const FString& NameSubstring)
{
	const int32 Count = SetPrimitiveVisibilityByName(GetWorld(), NameSubstring, true);
	UE_LOG(LogCGCheat, Warning, TEXT("[CG_ShowMesh] '%s' 부분일치 프리미티브 %d개 표시"), *NameSubstring, Count);
}

void UCGCheatManager::CG_UnlockInput()
{
	AMainMapPlayerController* MainPC = Cast<AMainMapPlayerController>(GetOuterAPlayerController());
	if (!MainPC)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[CG_UnlockInput] MainMap 계열 PC 아님 — 복원 불가"));
		return;
	}

	MainPC->GoToNormalMode();

	// CommonUI 라우터의 잔류 입력컨피그(Menu=게임입력 차단)도 함께 리셋 — enum 복원만으론 안 풀리는 잠금 대비
	if (ULocalPlayer* LP = MainPC->GetLocalPlayer())
	{
		if (UCommonUIActionRouterBase* Router = LP->GetSubsystem<UCommonUIActionRouterBase>())
		{
			Router->SetActiveUIInputConfig(FUIInputConfig(ECommonInputMode::All, EMouseCaptureMode::NoCapture));
		}
	}

	UE_LOG(LogCGCheat, Warning, TEXT("[CG_UnlockInput] InputMode 강제 Normal + CommonUI 라우터 All 복원 완료"));
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green, TEXT("[CG_UnlockInput] 입력모드 Normal + 라우터 All 복원"));
	}
}

// 레벨 전환 오버레이 ─────────────────────────────────────────

void UCGCheatManager::CG_PreviewTransition(float Seconds, FString TipKey)
{
#if !UE_BUILD_SHIPPING
	UCGGameInstance* GI = Cast<UCGGameInstance>(UGameplayStatics::GetGameInstance(this));
	if (!GI)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[CG_PreviewTransition] CGGameInstance 없음"));
		return;
	}
	// PreviewLevelTransition 자체가 Shipping 에 없다 ― 치트 cpp 는 Shipping 에서도 컴파일된다
	GI->PreviewLevelTransition(Seconds, TipKey);
#endif
}

void UCGCheatManager::CG_PreviewCityOpening()
{
#if !UE_BUILD_SHIPPING
	UWorld* World = GetWorld();
	ACGGameModeBase* CityMode = World ? World->GetAuthGameMode<ACGGameModeBase>() : nullptr;
	if (!CityMode || !CityMode->PreviewCityOpening())
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[CG_PreviewCityOpening] 미리보기를 시작할 수 없습니다 (자세한 상태는 CityOpening 로그 확인)."));
	}
#endif
}

void UCGCheatManager::CG_ListTips()
{
	UGameInstance* GI = UGameplayStatics::GetGameInstance(this);
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TableMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[CG_ListTips] TableManager 없음"));
		return;
	}
	const TArray<FLoadingTipTable>& Rows = TableMgr->GetLoadingTips();
	const UEnum* ContextEnum = StaticEnum<ELoadingTipContext>();
	int32 Overlong = 0;
	for (const FLoadingTipTable& Row : Rows)
	{
		const FString Body = Row.Body.ToString();
		const bool bOverlong = Body.Len() > FLoadingTipRules::MaxBodyChars;
		Overlong += bOverlong ? 1 : 0;
		UE_LOG(LogCGCheat, Warning, TEXT("[CG_ListTips] %-14s %-10s %-12s w=%-3d len=%-3d%s | %s"),
			*Row.TipKey.ToString(), *Row.Category.ToString(),
			ContextEnum ? *ContextEnum->GetNameStringByValue(static_cast<int64>(Row.Context)) : TEXT("?"),
			Row.Weight, Body.Len(), bOverlong ? TEXT(" OVER") : TEXT(""), *Body);
	}
	UE_LOG(LogCGCheat, Warning, TEXT("[CG_ListTips] %d행 (상한 %d자 초과 %d행)"),
		Rows.Num(), FLoadingTipRules::MaxBodyChars, Overlong);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, Overlong > 0 ? FColor::Yellow : FColor::Green,
			FString::Printf(TEXT("[CG_ListTips] %d행 / 초과 %d행 (상세는 Output Log)"), Rows.Num(), Overlong));
	}
}

// 직원 이동 속도 / 로코모션 ─────────────────────────────────────────

namespace
{
	const TCHAR* BehaviorModeName(int32 Index)
	{
		switch (Index)
		{
		case 0: return TEXT("Idle");
		case 1: return TEXT("Stage");
		case 2: return TEXT("Operation");
		default: return TEXT("?");
		}
	}

	int32 GatherOfficeworkers(UWorld* World, TArray<AOfficeworker*>& Out)
	{
		Out.Reset();
		TArray<AActor*> Found;
		UGameplayStatics::GetAllActorsOfClass(World, AOfficeworker::StaticClass(), Found);
		for (AActor* A : Found)
		{
			if (AOfficeworker* Worker = Cast<AOfficeworker>(A))
			{
				Out.Add(Worker);
			}
		}
		return Out.Num();
	}
}

void UCGCheatManager::WorkerBolt(int32 Count)
{
	UWorld* W = GetWorld();
	if (!W) return;

	TArray<AOfficeworker*> Workers;
	const int32 Total = GatherOfficeworkers(W, Workers);
	const int32 Limit = (Count < 0) ? Total : FMath::Min(Count, Total);

	// 슬랙 루프는 Stage 전용 — 다른 모드에서 강제 진입시켜도 TickFatigueSlack 이 다음 프레임에
	// 페이즈를 지워서 아무 일도 안 일어난다. 조용히 실패하면 안 되니 명시적으로 알린다.
	int32 Applied = 0;
	int32 SkippedNotStage = 0;
	for (int32 i = 0; i < Limit; ++i)
	{
		UEmployeeBehaviorComponent* Comp = Workers[i]->BehaviorComponent;
		if (!Comp) continue;
		if (Comp->CurrentBehaviorMode != EEmployeeBehaviorMode::Stage)
		{
			++SkippedNotStage;
			continue;
		}
		Comp->ForceSlackBolt();
		++Applied;
	}

	if (Applied == 0)
	{
		UE_LOG(LogCGCheat, Warning,
			TEXT("[Cheat:WorkerBolt] 발동 0명 — 대상 %d 중 %d명이 Stage 모드가 아님. ")
			TEXT("번아웃 배회는 개발(Stage) 중에만 동작하므로 프로젝트를 진행시킨 뒤 다시 실행할 것."),
			Total, SkippedNotStage);
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 6.0f, FColor::Yellow,
				TEXT("[WorkerBolt] 발동 0명 — Stage 모드 필요"));
		}
		return;
	}

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:WorkerBolt] 번아웃 배회 발동 %d명 (대상 %d, Stage 아님 %d)"),
		Applied, Total, SkippedNotStage);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
			FString::Printf(TEXT("[WorkerBolt] 뛰쳐나감 %d명 (Stage 아님 %d)"), Applied, SkippedNotStage));
	}
}

void UCGCheatManager::BoltStatus(float StepSeconds)
{
	UWorld* W = GetWorld();
	if (!W) { return; }

	if (StepSeconds <= 0.f) { StepSeconds = 15.f; }

	TArray<AOfficeworker*> Workers;
	const int32 Total = GatherOfficeworkers(W, Workers);
	if (Total == 0)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:BoltStatus] 사무실에 직원 0명"));
		return;
	}

	UEmployeeManager* EmpMgr = W->GetGameInstance() ? W->GetGameInstance()->GetSubsystem<UEmployeeManager>() : nullptr;

	UE_LOG(LogCGCheat, Warning, TEXT("=== 폭주 확률 진단 (판 %.0f초 기준) ==="), StepSeconds);

	float SumExpected = 0.f;
	for (AOfficeworker* Worker : Workers)
	{
		UEmployeeBehaviorComponent* Comp = Worker ? Worker->BehaviorComponent : nullptr;
		if (!Comp) { continue; }

		// 실효 초당 확률은 컴포넌트가 계산한 값을 그대로 읽는다 — 치트가 공식을 재구현하면 본체와 어긋난다
		const float PerSec = Comp->GetEffectiveBoltChance();
		const float PerStep = 1.f - FMath::Pow(1.f - PerSec, StepSeconds);
		SumExpected += PerStep;

		int32 Composure = -1;
		if (EmpMgr)
		{
			if (FEmployeeInstance* Emp = EmpMgr->FindEmployee(Worker->GetEmployeeID()))
			{
				Composure = Emp->Stats.Composure + UEmployeeTypeHelper::GetEnhanceStatBonus(Emp->EnhancementLevel);
			}
		}

		UE_LOG(LogCGCheat, Warning,
			TEXT("  직원 %d: 유효침착성 %d · 초당 %.4f%% · 판당 %.1f%% · 모드 %d"),
			Worker->GetEmployeeID(), Composure, PerSec * 100.f, PerStep * 100.f,
			static_cast<int32>(Comp->CurrentBehaviorMode));
	}

	UE_LOG(LogCGCheat, Warning,
		TEXT("  => 판당 기대 폭주 인원: %.2f명 / %d명 (개발 모드 직원만 실제 굴림)"),
		SumExpected, Total);

	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 8.0f, FColor::Cyan,
			FString::Printf(TEXT("[BoltStatus] 판 %.0fs · 기대 %.2f명 / %d명"), StepSeconds, SumExpected, Total));
	}
}

void UCGCheatManager::WorkerSpeed(float NewSpeed)
{
	UWorld* W = GetWorld();
	if (!W) return;

	TArray<AOfficeworker*> Workers;
	const int32 Total = GatherOfficeworkers(W, Workers);
	const bool bRestore = (NewSpeed < 0.f);

	int32 Applied = 0;
	for (AOfficeworker* Worker : Workers)
	{
		if (bRestore)
		{
			if (Worker->BehaviorComponent)
			{
				Worker->BehaviorComponent->ApplyMoveSpeed();
				++Applied;
			}
			continue;
		}

		if (UCharacterMovementComponent* Move = Worker->GetCharacterMovement())
		{
			Move->MaxWalkSpeed = NewSpeed;
			++Applied;
		}
	}

	const FString Desc = bRestore
		? FString::Printf(TEXT("페이즈 기준값 복귀 (%d명)"), Applied)
		: FString::Printf(TEXT("MaxWalkSpeed=%.0f (%d명)"), NewSpeed, Applied);

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:WorkerSpeed] %s — 대상 %d"), *Desc, Total);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
			FString::Printf(TEXT("[WorkerSpeed] %s"), *Desc));
	}
}

void UCGCheatManager::WorkerSpeedStatus()
{
	UWorld* W = GetWorld();
	if (!W) return;

	TArray<AOfficeworker*> Workers;
	const int32 Total = GatherOfficeworkers(W, Workers);

	UE_LOG(LogCGCheat, Warning,
		TEXT("[Cheat:WorkerSpeedStatus] 직원 %d명 — Speed 는 실측 속도(ABP 블렌드스페이스 축 입력값)"), Total);

	for (AOfficeworker* Worker : Workers)
	{
		const UCharacterMovementComponent* Move = Worker->GetCharacterMovement();
		const UEmployeeBehaviorComponent* Comp = Worker->BehaviorComponent;
		const int32 ModeIdx = Comp ? static_cast<int32>(Comp->CurrentBehaviorMode) : -1;
		const float MaxWalk = Move ? Move->MaxWalkSpeed : -1.f;

		// 속도를 결정하는 건 모드가 아니라 슬랙 페이즈다. 페이즈는 private 이라
		// MaxWalkSpeed 가 Bolt 값인지로 역판정해 표시한다(왜 450 인지 바로 보이게).
		const TCHAR* Band = TEXT("?");
		if (Comp)
		{
			if (FMath::IsNearlyEqual(MaxWalk, Comp->MoveSpeedBolt)) { Band = TEXT("BOLT"); }
			else if (FMath::IsNearlyEqual(MaxWalk, Comp->MoveSpeedWalk)) { Band = TEXT("walk"); }
			else { Band = TEXT("override"); }
		}

		UE_LOG(LogCGCheat, Warning, TEXT("  [%d] Mode=%s  Band=%s  MaxWalkSpeed=%.0f  Speed=%.1f"),
			Worker->GetEmployeeID(), BehaviorModeName(ModeIdx), Band,
			MaxWalk, Worker->GetVelocity().Size2D());
	}
}

// ========== 직원 얼굴 ==========

void UCGCheatManager::Face_Set(int32 ExpressionIndex)
{
	UWorld* W = GetWorld();
	if (!W) return;

	const int32 MaxIndex = static_cast<int32>(EWorkerFaceExpression::Max);
	if (ExpressionIndex < -1 || ExpressionIndex >= MaxIndex)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Face_Set] 표정 번호는 -1(해제) 또는 0~%d"), MaxIndex - 1);
		return;
	}
	const EWorkerFaceExpression Expression = ExpressionIndex < 0
		? EWorkerFaceExpression::Max : static_cast<EWorkerFaceExpression>(ExpressionIndex);

	int32 Applied = 0;
	for (TActorIterator<AFunnyOfficeworker> It(W); It; ++It)
	{
		AFunnyOfficeworker* Worker = *It;
		// 증명사진 리그는 촬영 스냅샷이라 고정 표정이 사진에 박히면 안 된다
		if (!Worker || Worker->bIsPortraitMode) continue;
		Worker->SetDebugFaceOverride(Expression);
		++Applied;
	}

	const FString Label = ExpressionIndex < 0 ? FString(TEXT("해제"))
		: StaticEnum<EWorkerFaceExpression>()->GetDisplayNameTextByValue(ExpressionIndex).ToString();
	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Face_Set] 직원 %d명 표정 = %d (%s)"), Applied, ExpressionIndex, *Label);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 4.0f, FColor::Green,
			FString::Printf(TEXT("[Face_Set] %d명 → %d %s"), Applied, ExpressionIndex, *Label));
	}
}

// ========== 프로젝트 진척 / 도감 ==========

namespace
{
	// 치트 4종 공용 컨텍스트. 오피스(WorldSubsystem) + 세이브가 둘 다 있어야 의미가 있다.
	struct FProjCheatCtx
	{
		UOfficeStageProgressManager* StageMgr = nullptr;
		UTableManagerSubsystem* TableMgr = nullptr;
		USaveGame_GameData* SaveData = nullptr;
		ECompanyType Industry = ECompanyType::Game;
		int32 BuildingIndex = INDEX_NONE;
		bool bOK = false;
	};

	FProjCheatCtx ResolveProjCheatCtx(UWorld* World, const TCHAR* Tag)
	{
		FProjCheatCtx Ctx;
		Ctx.StageMgr = World ? World->GetSubsystem<UOfficeStageProgressManager>() : nullptr;
		if (!Ctx.StageMgr)
		{
			UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:%s] UOfficeStageProgressManager 없음 (OfficeMap 에서 실행)"), Tag);
			return Ctx;
		}
		UCGGameInstance* GI = UCGGameInstance::GetInstance();
		Ctx.TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
		if (USaveLoadManager* SaveMgr = GI ? GI->GetSubsystem<USaveLoadManager>() : nullptr)
		{
			Ctx.SaveData = SaveMgr->GetCurrentSaveData();
		}
		if (!Ctx.TableMgr || !Ctx.SaveData)
		{
			UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:%s] TableManager/SaveData 없음"), Tag);
			return Ctx;
		}
		Ctx.Industry = GI->GetCurrentBuildingCompanyType();
		Ctx.BuildingIndex = GI->GetCurrentManagedBuildingIndex();
		if (Ctx.BuildingIndex < 0)
		{
			UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:%s] 현재 관리 건물 없음"), Tag);
			return Ctx;
		}
		Ctx.bOK = true;
		return Ctx;
	}
}

void UCGCheatManager::Proj_Seed(int32 Count, int32 Review)
{
	FProjCheatCtx Ctx = ResolveProjCheatCtx(GetWorld(), TEXT("Proj_Seed"));
	if (!Ctx.bOK) { return; }

	FProjectTierProgress Progress = Ctx.StageMgr->GetTierProgress();
	int32 BandStart = 0, BandEnd = 0;
	FProjectTierProgress::GetTierProjectRange(Progress.CurrentTier, BandStart, BandEnd);

	int32 Added = 0;
	for (int32 Idx = 1; Idx <= BandEnd && Added < Count; ++Idx)
	{
		if (Progress.ClearedProjects.Contains(Idx)) { continue; }

		bool bRowOK = false;
		const FProjectData Row = Ctx.TableMgr->GetProjectData(Ctx.Industry, Idx, bRowOK);
		if (!bRowOK) { continue; }
		// 미저작 행은 패널이 걸러내므로 시드에서도 제외 — 안 그러면 안 보이는 이력만 쌓인다
		if (!Row.IsPitchReady()) { continue; }

		Progress.ClearedProjects.Add(Idx);

		const int32 NewReview = (Review > 0) ? FMath::Clamp(Review, 1, 40) : FMath::RandRange(12, 34);

		// 실제 출시 경로(ComputeReviewAndDiscovery)와 같은 건물별 갱신 규칙.
		const ECompanyType SeedIndustry = Ctx.Industry;
		FShippedProjectRecord* Existing = ShippedProjectRecords::Find(
			Ctx.SaveData->GameData.ShippedProjects, Ctx.BuildingIndex, SeedIndustry, Idx);

		if (Existing)
		{
			Existing->ReviewScore = FMath::Max(Existing->ReviewScore, NewReview);
		}
		else
		{
			FShippedProjectRecord Rec;
			Rec.ProjectName = Row.ProjectName.IsEmpty()
				? FString::Printf(TEXT("%s %s"), *Row.Material.ToString(), *Row.Genre.ToString())
				: Row.ProjectName.ToString();
			Rec.Industry = SeedIndustry;
			Rec.BuildingIndex = Ctx.BuildingIndex;
			Rec.ProjectIndex = Idx;
			Rec.Genre = Row.Genre;
			Rec.Material = Row.Material;
			Rec.ReviewScore = NewReview;
			Rec.CumulativeRevenue = static_cast<int64>(Idx) * 10000;
			Ctx.SaveData->GameData.ShippedProjects.Add(Rec);
		}
		++Added;
	}

	Ctx.StageMgr->SetTierProgress(Progress);
	Ctx.StageMgr->SyncTierProgressToSave();   // 안 부르면 오피스 이탈 시 시드가 통째로 날아간다
	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Proj_Seed] %d건 기록 (티어 %d, 총 개발이력 %d)"),
		Added, Progress.CurrentTier, Progress.ClearedProjects.Num());
}

void UCGCheatManager::Proj_SetTier(int32 Tier)
{
	FProjCheatCtx Ctx = ResolveProjCheatCtx(GetWorld(), TEXT("Proj_SetTier"));
	if (!Ctx.bOK) { return; }

	FProjectTierProgress Progress = Ctx.StageMgr->GetTierProgress();
	Progress.CurrentTier = FMath::Clamp(Tier, 1, TierConstants::MAX_TIER);
	Ctx.StageMgr->SetTierProgress(Progress);
	Ctx.StageMgr->SyncTierProgressToSave();
	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Proj_SetTier] 현재 티어 = %d"), Progress.CurrentTier);
}

void UCGCheatManager::Proj_ClearHistory()
{
	FProjCheatCtx Ctx = ResolveProjCheatCtx(GetWorld(), TEXT("Proj_ClearHistory"));
	if (!Ctx.bOK) { return; }

	FProjectTierProgress Progress = Ctx.StageMgr->GetTierProgress();
	const int32 HadDev = Progress.ClearedProjects.Num();
	Progress.ClearedProjects.Empty();
	Progress.MilestoneRewardedTiers.Empty();
	Progress.bAllProjectsMilestoneRewarded = false;
	Ctx.StageMgr->SetTierProgress(Progress);

	const int32 HadShip = Ctx.SaveData->GameData.ShippedProjects.RemoveAll(
		[BuildingIndex = Ctx.BuildingIndex](const FShippedProjectRecord& Record)
		{ return Record.BuildingIndex == BuildingIndex; });
	Ctx.StageMgr->SyncTierProgressToSave();

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Proj_ClearHistory] 개발이력 %d건 / 출시기록 %d건 삭제"), HadDev, HadShip);
}

void UCGCheatManager::Proj_State()
{
	FProjCheatCtx Ctx = ResolveProjCheatCtx(GetWorld(), TEXT("Proj_State"));
	if (!Ctx.bOK) { return; }

	const FProjectTierProgress& Progress = Ctx.StageMgr->GetTierProgress();
	int32 Shipped = 0;
	for (const FShippedProjectRecord& Rec : Ctx.SaveData->GameData.ShippedProjects)
	{
		if (Rec.Industry == Ctx.Industry && Rec.BuildingIndex == Ctx.BuildingIndex) { ++Shipped; }
	}

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Proj_State] 산업=%s 티어=%d 개발이력=%d 출시기록=%d"),
		*UEnum::GetValueAsString(Ctx.Industry), Progress.CurrentTier,
		Progress.ClearedProjects.Num(), Shipped);

	FString Line;
	for (int32 Idx : Progress.ClearedProjects) { Line += FString::Printf(TEXT("%d "), Idx); }
	UE_LOG(LogCGCheat, Warning, TEXT("  개발한 인덱스: %s"), Line.IsEmpty() ? TEXT("(없음)") : *Line);
}

// ============================================================================
// 생산 주문서 / 공장 라인 치트
// ============================================================================

namespace CGProdCheat
{

	static FString EnumStr(const UEnum* E, int64 V)
	{
		return E ? E->GetNameStringByValue(V) : TEXT("?");
	}

	// 국가명 -> enum. 실패 시 로그 남기고 false.
	static bool ResolveCountry(const FString& Name, const TCHAR* Tag, ECountryType& Out)
	{
		const UEnum* E = StaticEnum<ECountryType>();
		const int64 V = E ? E->GetValueByNameString(Name) : INDEX_NONE;
		if (V == INDEX_NONE)
		{
			UE_LOG(LogCGCheat, Warning,
				TEXT("[Cheat:%s] Country not found: %s (예: Korea, China, Japan, Germany, USA)"), Tag, *Name);
			return false;
		}
		Out = static_cast<ECountryType>(V);
		return true;
	}

	// 자원을 정확히 그 수량으로. Set API 가 없어 델타로 맞춘다.
	static void SetExact(UResourceItemManager* ResMgr, EResourceType T, int64 Amount)
	{
		const int64 Have = ResMgr->GetResourceAmount(T);
		const int64 Delta = Amount - Have;
		if (Delta > 0)      ResMgr->StoreResource(T, Delta, /*bShouldSave=*/false);
		else if (Delta < 0) ResMgr->SpendResource(T, -Delta, /*bShouldSave=*/false);
	}

	// 주문 1건을 "제품 · 등급 · 남은수량 · 제작가능수(병목)" 한 줄로
	static FString DescribeOrder(UProductionOrderManager* OrderMgr, UTableManagerSubsystem* TableMgr,
		const FProductionOrder& Order)
	{
		FString ProductName = Order.ProductName;
		bool bProjOk = false;
		const FProjectData Proj = TableMgr->GetProjectData(Order.CompanyType, Order.ProjectIndex, bProjOk);
		if (bProjOk && !Proj.ProjectName.IsEmpty()) ProductName = Proj.ProjectName.ToString();

		EResourceType Bottleneck = EResourceType::None;
		bool bSupplyBound = false;
		const int32 MaxProducible = OrderMgr->GetMaxProducible(Order, Bottleneck, bSupplyBound);
		const UEnum* ResEnum = StaticEnum<EResourceType>();

		// 병목 이름이 비면(Bottleneck=None) 제품 입력(칩)이 상한을 정한 것 — 자원 열거값을 그대로 찍으면
		// 칩 체인이 정상인데도 "None 부족" 으로 보여 CSV 검증이 오판한다. 인덱스·소요까지 찍어 행을 바로 대조한다.
		FString BoundName = EnumStr(ResEnum, static_cast<int64>(Bottleneck));
		if (bSupplyBound && Bottleneck == EResourceType::None)
		{
			bool bRecipeOk = false;
			const FProductRecipeTable Recipe = TableMgr->GetProductRecipe(Order.CompanyType, Order.ProjectIndex, bRecipeOk);
			int32 NeedIndex = 0;
			int32 NeedQty = 0;
			if (bRecipeOk && Recipe.GetProductInput(NeedIndex, NeedQty))
			{
				bool bInputOk = false;
				const FProjectData InputProj = TableMgr->GetProjectData(Order.CompanyType, NeedIndex, bInputOk);
				const FString InputName = (bInputOk && !InputProj.ProjectName.IsEmpty())
					? InputProj.ProjectName.ToString() : FString(TEXT("?"));
				BoundName = FString::Printf(TEXT("제품idx%d %s x%d"), NeedIndex, *InputName, NeedQty);
			}
		}

		FString Cap;
		if (MaxProducible <= 0)
		{
			Cap = FString::Printf(TEXT("제작불가(%s 부족)"), *BoundName);
		}
		else if (bSupplyBound)
		{
			Cap = FString::Printf(TEXT("%d개까지(상한 %s)"), MaxProducible, *BoundName);
		}
		else
		{
			Cap = FString::Printf(TEXT("%d개(주문서 전량)"), MaxProducible);
		}

		return FString::Printf(TEXT("  #%-4d %-12s idx=%-3d %-16s 등급%s 남은%3d  -> %s"),
			Order.OrderID,
			*EnumStr(StaticEnum<ECompanyType>(), static_cast<int64>(Order.CompanyType)),
			Order.ProjectIndex, *ProductName,
			*EnumStr(StaticEnum<EQualityGrade>(), static_cast<int64>(Order.Grade)),
			Order.RemainingQuantity, *Cap);
	}
}

void UCGCheatManager::Prod_Country(const FString& CountryName)
{
	UWorld* W = GetWorld();
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	UProductionOrderManager* OrderMgr = GI ? GI->GetSubsystem<UProductionOrderManager>() : nullptr;
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	UWorldFactoryManager* FactoryMgr = GI ? GI->GetSubsystem<UWorldFactoryManager>() : nullptr;
	if (!OrderMgr || !TableMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Prod_Country] 매니저 없음"));
		return;
	}

	ECountryType Country;
	if (!CGProdCheat::ResolveCountry(CountryName, TEXT("Prod_Country"), Country)) return;

	bool bInfoOk = false;
	const FCountryInfoTable Info = TableMgr->GetCountryInfo(Country, bInfoOk);
	if (!bInfoOk)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Prod_Country] DT_CountryInfo 행 없음: %s"), *CountryName);
		return;
	}

	FString Industries;
	for (ECompanyType C : Info.SupportedIndustries)
	{
		Industries += CGProdCheat::EnumStr(StaticEnum<ECompanyType>(), static_cast<int64>(C)) + TEXT(" ");
	}
	if (Industries.IsEmpty()) Industries = TEXT("(제한 없음 - 전 산업)");

	UE_LOG(LogCGCheat, Warning, TEXT("===== [%s] 제작 가능 목록 ====="), *CountryName);
	UE_LOG(LogCGCheat, Warning, TEXT("  지원 산업: %s"), *Industries);
	if (FactoryMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("  공장 라인: %d / %d"),
			FactoryMgr->GetActiveLineCount(Country), FactoryMgr->GetMaxLines(Country));
	}

	int32 Shown = 0;
	int32 Alive = 0;
	TMap<ECompanyType, int32> FilteredOut;   // 살아있는데 이 국가 산업과 안 맞은 것
	for (const FProductionOrder& Order : OrderMgr->GetAllOrders())
	{
		if (Order.IsConsumed()) continue;
		++Alive;
		if (Info.SupportedIndustries.Num() > 0 && !Info.SupportedIndustries.Contains(Order.CompanyType))
		{
			FilteredOut.FindOrAdd(Order.CompanyType)++;
			continue;
		}
		UE_LOG(LogCGCheat, Warning, TEXT("%s"), *CGProdCheat::DescribeOrder(OrderMgr, TableMgr, Order));
		++Shown;
	}

	// "0건" 은 두 가지 다른 상황이다 — 주문서가 없는 것과, 있는데 산업이 안 맞는 것.
	// 같은 문구로 말하면 진단이 막힌다.
	if (Shown == 0)
	{
		if (Alive == 0)
		{
			UE_LOG(LogCGCheat, Warning, TEXT("  주문서가 하나도 없습니다 - Prod_Seed 로 생성하세요"));
		}
		else
		{
			FString Breakdown;
			for (const TPair<ECompanyType, int32>& P : FilteredOut)
			{
				Breakdown += FString::Printf(TEXT("%s %d건  "),
					*CGProdCheat::EnumStr(StaticEnum<ECompanyType>(), static_cast<int64>(P.Key)), P.Value);
			}
			UE_LOG(LogCGCheat, Warning,
				TEXT("  주문서 %d건이 있지만 %s 의 지원 산업과 하나도 안 맞습니다."), Alive, *CountryName);
			UE_LOG(LogCGCheat, Warning, TEXT("  걸러진 산업: %s"), *Breakdown);
			UE_LOG(LogCGCheat, Warning,
				TEXT("  → 전 산업을 받는 China / USA 로 보거나, 해당 산업 국가로 확인하세요 (Japan=Electronics, Germany=Automobile)."));
		}
	}
	UE_LOG(LogCGCheat, Warning, TEXT("===== 표시 %d건 / 전체 %d건 ====="), Shown, Alive);
}

void UCGCheatManager::Prod_Orders()
{
	UWorld* W = GetWorld();
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	UProductionOrderManager* OrderMgr = GI ? GI->GetSubsystem<UProductionOrderManager>() : nullptr;
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!OrderMgr || !TableMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Prod_Orders] 매니저 없음"));
		return;
	}

	UE_LOG(LogCGCheat, Warning, TEXT("===== 생산 주문서 전량 ====="));
	int32 Alive = 0;
	for (const FProductionOrder& Order : OrderMgr->GetAllOrders())
	{
		if (Order.IsConsumed()) continue;
		UE_LOG(LogCGCheat, Warning, TEXT("%s"), *CGProdCheat::DescribeOrder(OrderMgr, TableMgr, Order));
		++Alive;
	}
	UE_LOG(LogCGCheat, Warning, TEXT("===== %d건 (총 잔여 %d개) ====="),
		Alive, OrderMgr->GetTotalRemainingQuantity());
}

void UCGCheatManager::Prod_Seed(int32 Count)
{
	UWorld* W = GetWorld();
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	UProductionOrderManager* OrderMgr = GI ? GI->GetSubsystem<UProductionOrderManager>() : nullptr;
	if (!OrderMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Prod_Seed] UProductionOrderManager 없음"));
		return;
	}

	const int32 Made = OrderMgr->SpawnTestOrdersFromTable(Count);
	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Prod_Seed] 주문서 %d건 생성"), Made);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
			FString::Printf(TEXT("[Prod_Seed] %d orders"), Made));
	}
}

void UCGCheatManager::Prod_MatFill(int64 Amount)
{
	UWorld* W = GetWorld();
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	UResourceItemManager* ResMgr = GI ? GI->GetSubsystem<UResourceItemManager>() : nullptr;
	if (!ResMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Prod_MatFill] UResourceItemManager 없음"));
		return;
	}

	for (EResourceType T : FProductRecipeTable::GetAllRawMaterialTypes())
	{
		CGProdCheat::SetExact(ResMgr, T, Amount);
	}
	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Prod_MatFill] 원자재 10종 = %lld"), Amount);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
			FString::Printf(TEXT("[Prod_MatFill] all raw = %lld"), Amount));
	}
}

void UCGCheatManager::Prod_MatSet(const FString& ResourceName, int64 Amount)
{
	UWorld* W = GetWorld();
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	UResourceItemManager* ResMgr = GI ? GI->GetSubsystem<UResourceItemManager>() : nullptr;
	if (!ResMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Prod_MatSet] UResourceItemManager 없음"));
		return;
	}

	const UEnum* ResEnum = StaticEnum<EResourceType>();
	const int64 V = ResEnum ? ResEnum->GetValueByNameString(ResourceName) : INDEX_NONE;
	if (V == INDEX_NONE)
	{
		UE_LOG(LogCGCheat, Warning,
			TEXT("[Cheat:Prod_MatSet] Resource not found: %s (IronOre/Copper/Silicon/Lithium/Oil/RareEarth/Aluminum/Gold/DiamondOre)"),
			*ResourceName);
		return;
	}

	const EResourceType T = static_cast<EResourceType>(V);
	const int64 Before = ResMgr->GetResourceAmount(T);
	CGProdCheat::SetExact(ResMgr, T, Amount);
	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Prod_MatSet] %s: %lld -> %lld"), *ResourceName, Before, Amount);
}

void UCGCheatManager::Fac_Lines(const FString& CountryName)
{
	UWorld* W = GetWorld();
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	UWorldFactoryManager* FactoryMgr = GI ? GI->GetSubsystem<UWorldFactoryManager>() : nullptr;
	if (!FactoryMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Fac_Lines] UWorldFactoryManager 없음"));
		return;
	}

	ECountryType Country;
	if (!CGProdCheat::ResolveCountry(CountryName, TEXT("Fac_Lines"), Country)) return;

	const int32 Active = FactoryMgr->GetActiveLineCount(Country);
	const int32 Max = FactoryMgr->GetMaxLines(Country);
	UE_LOG(LogCGCheat, Warning, TEXT("===== [%s] 공장 라인 %d / %d ====="), *CountryName, Active, Max);
	UE_LOG(LogCGCheat, Warning, TEXT("  속도배율=%.2f 보상배율=%.2f"),
		FactoryMgr->GetSpeedMultiplier(Country), FactoryMgr->GetRewardMultiplier(Country));

	for (const FWorldFactoryLineState& Line : FactoryMgr->GetActiveLines(Country))
	{
		UE_LOG(LogCGCheat, Warning, TEXT("  Line#%-3d %-16s %lld / %lld  rate=%.3f/s %s"),
			Line.LineId, *Line.ProductName.ToString(), Line.CurrentQty, Line.TargetQty,
			Line.RatePerSecond, Line.bCompleted ? TEXT("[완료]") : TEXT(""));
	}
}

void UCGCheatManager::Fac_FillLines(const FString& CountryName)
{
	UWorld* W = GetWorld();
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	UWorldFactoryManager* FactoryMgr = GI ? GI->GetSubsystem<UWorldFactoryManager>() : nullptr;
	if (!FactoryMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Fac_FillLines] UWorldFactoryManager 없음"));
		return;
	}

	ECountryType Country;
	if (!CGProdCheat::ResolveCountry(CountryName, TEXT("Fac_FillLines"), Country)) return;

	const int32 Max = FactoryMgr->GetMaxLines(Country);
	int32 Started = 0;
	const TSoftObjectPtr<UTexture2D> NoIcon;   // nullptr 직접 전달은 TSoftObjectPtr 생성자 모호
	// 재료 차감 없는 더미 라인 - "라인 가득" UI 상태만 만들기 위한 것
	while (FactoryMgr->GetActiveLineCount(Country) < Max)
	{
		// 업종 없음 = 수령해도 창고에 완제품이 생기지 않는 더미
		const int32 Id = FactoryMgr->StartProduction(
			Country, ECompanyType::None, /*ProductIndex=*/1,
			FText::FromString(TEXT("치트 더미")), NoIcon,
			/*BaseRatePerSecond=*/0.01f, /*TargetQty=*/9999);
		if (Id <= 0) break;
		++Started;
	}

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Fac_FillLines] %s: 더미 %d개 시작 -> %d / %d  (되돌리기 = Fac_ClearLines %s)"),
		*CountryName, Started, FactoryMgr->GetActiveLineCount(Country), Max, *CountryName);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Yellow,
			FString::Printf(TEXT("[Fac_FillLines] %s %d/%d"), *CountryName,
				FactoryMgr->GetActiveLineCount(Country), Max));
	}
}

void UCGCheatManager::Fac_ClearLines(const FString& CountryName)
{
	UWorld* W = GetWorld();
	UGameInstance* GI = W ? W->GetGameInstance() : nullptr;
	UWorldFactoryManager* FactoryMgr = GI ? GI->GetSubsystem<UWorldFactoryManager>() : nullptr;
	if (!FactoryMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Fac_ClearLines] UWorldFactoryManager 없음"));
		return;
	}

	ECountryType Country;
	if (!CGProdCheat::ResolveCountry(CountryName, TEXT("Fac_ClearLines"), Country)) return;

	// 실제 라인만 즉시 완료시켜 완제품을 받고, 남은 슬롯(더미·수령 보류)은 RemoveLine 으로 비운다.
	// 수령·RemoveLine 이 원본 배열을 줄이므로 사본으로 돈다.
	const TArray<FWorldFactoryLineState> Lines = FactoryMgr->GetActiveLines(Country);
	for (const FWorldFactoryLineState& Line : Lines)
	{
		if (Line.CompanyType != ECompanyType::None)
		{
			FactoryMgr->InstantFinishLine(Country, Line.LineId);
		}
	}

	// 일괄 수령 경로 — 라인마다 저장하지 않고 끝에서 한 번만 저장한다
	OverseasActions::ClaimCountryFactory(GI, Country);

	int32 Cleared = 0;
	for (const FWorldFactoryLineState& Line : Lines)
	{
		if (FactoryMgr->RemoveLine(Country, Line.LineId)) ++Cleared;
	}

	UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Fac_ClearLines] %s: %d개 비움 -> %d / %d"),
		*CountryName, Cleared, FactoryMgr->GetActiveLineCount(Country), FactoryMgr->GetMaxLines(Country));
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Green,
			FString::Printf(TEXT("[Fac_ClearLines] %s cleared %d"), *CountryName, Cleared));
	}
}

// ========== 진행 상태 프리셋 (UDevPresetSeeder) ==========

void UCGCheatManager::Preset_Apply(const FString& PresetRowName)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Preset_Apply] GameInstance not found"));
		return;
	}

	UDevPresetSeeder* Seeder = GI->GetSubsystem<UDevPresetSeeder>();
	if (!Seeder)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Preset_Apply] DevPresetSeeder not found"));
		return;
	}

	FName Row(*PresetRowName);
	if (PresetRowName.IsEmpty())
	{
		const UCGDevSettings* Dev = GetDefault<UCGDevSettings>();
		Row = Dev ? Dev->ProgressPresetRow : FName(TEXT("Mid"));
	}

	Seeder->ReapplyPreset(Row);

	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, FColor::Cyan,
			FString::Printf(TEXT("[Preset_Apply] %s"), *Row.ToString()));
	}
}

void UCGCheatManager::Preset_Verify(const FString& PresetRowName)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Preset_Verify] GameInstance not found"));
		return;
	}

	UDevPresetSeeder* Seeder = GI->GetSubsystem<UDevPresetSeeder>();
	if (!Seeder)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Preset_Verify] DevPresetSeeder not found"));
		return;
	}

	FName Row(*PresetRowName);
	if (PresetRowName.IsEmpty())
	{
		const UCGDevSettings* Dev = GetDefault<UCGDevSettings>();
		Row = Dev ? Dev->ProgressPresetRow : FName(TEXT("Mid"));
	}

	const int32 Failures = Seeder->VerifyPreset(Row);

	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 8.0f,
			Failures == 0 ? FColor::Green : FColor::Red,
			FString::Printf(TEXT("[Preset_Verify] %s : 실패 %d건 (자세한 건 로그)"), *Row.ToString(), Failures));
	}
}

// ========== 밸런스 검증 계측 ([BALV] 한 줄 로그) ==========

namespace
{
	// 하네스 파서 계약: `[BALV] <Name> k=v k=v ...` 한 줄. 값에 공백/등호가 섞이면 키가 잘못 잘리므로
	// 숫자(또는 got/target 슬래시쌍)만 넣는다. 프로젝트명 같은 자유 문자열은 절대 싣지 않는다.
	void EmitBalv(const FString& Payload)
	{
		UE_LOG(LogTemp, Display, TEXT("[BALV] %s"), *Payload);
	}
}

void UCGCheatManager::Balance_DumpDevScore()
{
	UWorld* CheatWorld = GetWorld();
	UOfficeStageProgressManager* StageMgr = CheatWorld ? CheatWorld->GetSubsystem<UOfficeStageProgressManager>() : nullptr;
	if (!StageMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Balance_DumpDevScore] OfficeMap 아님 — StageProgressManager 없음"));
		return;
	}

	const FStageProgressData& Data = StageMgr->GetProgressData();
	const float TotalDuration = StageMgr->GetTotalDuration();

	// 기여 인원 = 실제로 스폰된 오피스 직원 수 (A1 의 per-emp 분모)
	TArray<AOfficeworker*> Workers;
	GatherOfficeworkers(CheatWorld, Workers);

	FString Line = FString::Printf(TEXT("DevScore proj=%d tier=%d steps=%d emp=%d"),
		Data.ProjectID, StageMgr->GetTierProgress().CurrentTier, Data.Steps.Num(), Workers.Num());

	// 출시 스텝(DisciplineSlot=NONE)은 점수축이 없어 제외 — 인덱스는 활성 직능 스텝 기준으로 다시 매긴다
	int32 ActiveIndex = 0;
	for (const FStepRoundData& Step : Data.Steps)
	{
		if (Step.DisciplineSlot == INDEX_NONE)
		{
			continue;
		}
		Line += FString::Printf(TEXT(" s%d=%.4f/%.4f w%d=%d d%d=%d"),
			ActiveIndex, Step.AcquiredScore, Step.TargetScore,
			ActiveIndex, Step.Weight,
			ActiveIndex, Step.DisciplineSlot);
		++ActiveIndex;
	}

	Line += FString::Printf(TEXT(" q=%.4f grade=%s pass=%d running=%d remain=%.2f total=%.2f elapsed=%.2f retry=%d"),
		Data.CalculateQualityScore(),
		*QualityGradeToAlphabetString(Data.CalculateQualityGrade()),
		Data.MeetsMinimumClearScore() ? 1 : 0,
		Data.bIsTimerRunning ? 1 : 0,
		Data.RemainingTime,
		TotalDuration,
		FMath::Max(0.0f, TotalDuration - Data.RemainingTime),
		Data.RetryCount);

	EmitBalv(Line);
}

void UCGCheatManager::Balance_DumpEconomy()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Balance_DumpEconomy] GameInstance not found"));
		return;
	}

	UResourceItemManager* ResourceMgr = GI->GetSubsystem<UResourceItemManager>();
	UProjectOperationManager* OpMgr = GI->GetSubsystem<UProjectOperationManager>();
	USaveLoadManager* SaveLoadMgr = GI->GetSubsystem<USaveLoadManager>();
	UEmployeeManager* EmployeeMgr = GI->GetSubsystem<UEmployeeManager>();
	if (!ResourceMgr || !OpMgr || !SaveLoadMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Balance_DumpEconomy] Resource/Operation/SaveLoad 매니저 없음"));
		return;
	}

	FString Line = TEXT("Economy");

	// enum 순회 — TMap(ResourceBank) 직접 순회는 키 순서가 비보장이라 세션 간 diff 가 흔들린다
	for (int32 Raw = static_cast<int32>(EResourceType::None) + 1; Raw < static_cast<int32>(EResourceType::Count); ++Raw)
	{
		const EResourceType ResType = static_cast<EResourceType>(Raw);
		Line += FString::Printf(TEXT(" %s=%lld"),
			*EnumToString(ResType), static_cast<long long>(ResourceMgr->GetResourceAmount(ResType)));
	}

	// 빌딩 목록은 세이브가 정본 — 맵(MainMap/OfficeMap)에 따라 스폰 액터가 달라도 같은 집합을 낸다
	TArray<int32> BuildingIndices;
	if (USaveGame_GameData* SaveData = SaveLoadMgr->GetCurrentSaveData())
	{
		SaveData->GameData.OfficeDataMap.GetKeys(BuildingIndices);
	}
	BuildingIndices.Sort();

	Line += FString::Printf(TEXT(" ops=%d blds=%d"), OpMgr->GetActiveOperationCount(), BuildingIndices.Num());

	for (const int32 BuildingIndex : BuildingIndices)
	{
		const FOperationData* Op = OpMgr->GetOperationByBuildingID(BuildingIndex);
		// _earned = 운영 누적 매출(직원 드립 포함, 단조증가) — 금고 적립분과 분리해 봐야 A3/A4 귀속이 안 섞인다
		Line += FString::Printf(TEXT(" b%d_op=%d b%d_rate=%.4f b%d_stable=%.4f b%d_stored=%.2f b%d_cap=%.2f b%d_remain=%.1f b%d_earned=%.2f"),
			BuildingIndex, Op ? 1 : 0,
			BuildingIndex, Op ? Op->ActualRevenuePerSecond : 0.0f,
			BuildingIndex, OpMgr->GetVaultReferenceRatePerSecond(BuildingIndex),
			BuildingIndex, OpMgr->GetStoredRevenue(BuildingIndex),
			BuildingIndex, OpMgr->CalculateWarehouseCapacity(BuildingIndex),
			BuildingIndex, Op ? Op->RemainingTime : 0.0f,
			BuildingIndex, Op ? Op->TotalRevenueEarned : 0.0f);
	}

	// 방치 인원 2종: empUnassigned=배치 안 된 직원(세이브 기준), empIdle=오피스에서 Idle 모드로 도는 직원
	TArray<AOfficeworker*> Workers;
	int32 IdleWorkers = 0;
	if (UWorld* CheatWorld = GetWorld())
	{
		GatherOfficeworkers(CheatWorld, Workers);
		for (const AOfficeworker* Worker : Workers)
		{
			const UEmployeeBehaviorComponent* Behavior = Worker ? Worker->BehaviorComponent : nullptr;
			if (Behavior && Behavior->GetBehaviorMode() == EEmployeeBehaviorMode::Idle)
			{
				++IdleWorkers;
			}
		}
	}

	Line += FString::Printf(TEXT(" emp=%d empUnassigned=%d empOffice=%d empIdle=%d"),
		EmployeeMgr ? EmployeeMgr->GetEmployeeCount() : 0,
		EmployeeMgr ? EmployeeMgr->GetUnassignedEmployees().Num() : 0,
		Workers.Num(),
		IdleWorkers);

	EmitBalv(Line);
}

void UCGCheatManager::Balance_SimOffline(int32 Seconds)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (!GI)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Balance_SimOffline] GameInstance not found"));
		return;
	}

	USaveLoadManager* SaveLoadMgr = GI->GetSubsystem<USaveLoadManager>();
	if (!SaveLoadMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Balance_SimOffline] SaveLoadManager not found"));
		return;
	}

	const float SimSeconds = static_cast<float>(FMath::Max(0, Seconds));

	FOfflineGainsResult SimResult;
	if (!SaveLoadMgr->ComputeOfflineGains(SimSeconds, /*bApplyToSave=*/false, SimResult))
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Balance_SimOffline] 세이브 데이터 없음 — 계산 불가"));
		return;
	}

	// 실지급 경로는 60초 미만을 통째로 스킵한다. dry-run 은 계산을 그대로 내므로 그 사실을 함께 실어야 오독이 없다.
	const bool bWouldSkip = (SimSeconds < 60.0f);

	// 정산은 세이브의 CurrentOperation 스냅샷을 읽는데, 그건 SaveGameData 때만 갱신된다.
	// liveOps>0 인데 blds=0 이면 "세이브가 스테일" 이라는 뜻 — 조용한 0 측정을 이 키 하나로 구분한다.
	UProjectOperationManager* OpMgr = GI->GetSubsystem<UProjectOperationManager>();

	FString Line = FString::Printf(
		TEXT("SimOffline sec=%.0f gain=%.4f clipped=%.4f elapsedAdvance=%.4f blds=%d rows=%d skipped=%d liveOps=%d"),
		SimSeconds, SimResult.TotalGained, SimResult.TotalLostToVaultCap, SimResult.ElapsedAdvance,
		SimResult.EligibleBuildings, SimResult.Entries.Num(), bWouldSkip ? 1 : 0,
		OpMgr ? OpMgr->GetActiveOperationCount() : -1);

	for (const FOfflineGainEntry& GainEntry : SimResult.Entries)
	{
		Line += FString::Printf(TEXT(" b%d_raw=%.4f b%d_gain=%.4f b%d_loss=%.4f b%d_life=%d b%d_vaultLv=%d"),
			GainEntry.BuildingIndex, GainEntry.RawGain,
			GainEntry.BuildingIndex, GainEntry.ActualGain,
			GainEntry.BuildingIndex, GainEntry.LossByVault,
			GainEntry.BuildingIndex, GainEntry.bLifespanBound ? 1 : 0,
			GainEntry.BuildingIndex, GainEntry.VaultLevel);
	}

	EmitBalv(Line);
}

// ========== Balance_GateRun — A2 게이트 통과율 N판 자동 반복 ==========

namespace
{
	// 폴링 주기. 월드 타임 기준이라 slomo 가속 시 실시간 간격이 같이 줄어든다(= 가속해도 판정 지연이 안 늘어남).
	constexpr float BalvGatePollInterval = 0.1f;
}

void UCGCheatManager::Balance_GateRun(int32 Trials, int32 ProjectIndex, int32 DirectionValue)
{
	UWorld* CheatWorld = GetWorld();
	UOfficeStageProgressManager* StageMgr = CheatWorld ? CheatWorld->GetSubsystem<UOfficeStageProgressManager>() : nullptr;
	if (!StageMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Balance_GateRun] OfficeMap 아님 — StageProgressManager 없음"));
		return;
	}
	if (Trials <= 0)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Balance_GateRun] Trials 는 1 이상이어야 함 (입력 %d)"), Trials);
		return;
	}

	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	UEmployeeManager* EmpMgr = GI ? GI->GetSubsystem<UEmployeeManager>() : nullptr;
	UOfficeManager* OfficeMgr = CheatWorld->GetSubsystem<UOfficeManager>();
	if (!GI || !EmpMgr || !OfficeMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Balance_GateRun] 필수 매니저 없음 (GI=%d Employee=%d Office=%d)"),
			GI ? 1 : 0, EmpMgr ? 1 : 0, OfficeMgr ? 1 : 0);
		return;
	}

	// 이미 돌고 있으면 갈아탄다 — 폴링 타이머가 두 개 붙으면 판정이 두 번 나간다.
	if (BalvGateTrialsTotal > 0)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Balance_GateRun] 진행 중이던 실행을 중단하고 새로 시작"));
		BalvGateFinish(TEXT("새 실행으로 교체"));
	}

	// 착석이 A2 의 전제다. 배정된 책상이 없는 직원은 Stage 전환에서 텔레포트에 실패해 Idle 로 되돌아가고,
	// 기여 루프가 통째로 안 돌아 점수가 "조용한 0" 으로 나온다(= 측정이 아니라 거짓값).
	const int32 BuildingIdx = GI->GetCurrentManagedBuildingIndex();
	const TArray<FEmployeeInstance> Roster = EmpMgr->GetEmployeesInBuilding(BuildingIdx);
	int32 NewlySeated = 0;
	int32 AlreadySeated = 0;
	for (const FEmployeeInstance& Member : Roster)
	{
		// ⚠ bIsAssigned 는 "이 빌딩에 배치됨" 플래그지 "책상에 앉음" 이 아니다.
		// 그걸로 판정하면 전원이 '기존 착석' 으로 스킵돼 AutoSeat 가 한 번도 안 돌고, 좌석 없는 채로
		// 30판이 조용히 0점을 낸다(2026-08-02 실측 사고). 좌석 유무는 좌석 역조회로만 판정한다.
		if (OfficeMgr->FindWorkstationByEmployeeID(Member.EmployeeID) != nullptr)
		{
			++AlreadySeated;
			continue;
		}
		if (OfficeMgr->AutoSeatEmployee(Member.EmployeeID, nullptr) != nullptr)
		{
			++NewlySeated;
		}
	}

	BalvGateEmpCount = NewlySeated + AlreadySeated;
	if (BalvGateEmpCount <= 0)
	{
		UE_LOG(LogCGCheat, Warning,
			TEXT("[Cheat:Balance_GateRun] 착석 직원 0명 (빌딩 %d, 로스터 %d명, 배치된 책상 %d개) — 좌석이 없으면 기여가 0 이라 측정 불가"),
			BuildingIdx, Roster.Num(), OfficeMgr->GetPlacedWorkstations().Num());
		return;
	}
	// 전원 착석이 안 되면 그 자체가 측정 신뢰도 문제다 — 조용히 진행하지 않고 크게 남긴다.
	if (BalvGateEmpCount < Roster.Num())
	{
		UE_LOG(LogCGCheat, Warning,
			TEXT("[Cheat:Balance_GateRun] ⚠ 좌석 부족 — 로스터 %d명 중 %d명만 착석(책상 %d개). 미착석 인원은 기여하지 않는다."),
			Roster.Num(), BalvGateEmpCount, OfficeMgr->GetPlacedWorkstations().Num());
	}

	BalvGateTrialsTotal = Trials;
	BalvGateTrialIndex = 0;
	BalvGateProjectIndex = ProjectIndex;
	// EProjectDirection 는 uint8 4값 — 범위 밖 값을 그대로 캐스팅하면 튜닝 조회가 쓰레기를 문다.
	BalvGateDirectionValue = FMath::Clamp(DirectionValue, 0, 3);
	bBalvGateNeedStart = false;

	UE_LOG(LogCGCheat, Warning,
		TEXT("[Cheat:Balance_GateRun] 시작 — %d판 / proj=%d dir=%d / 착석 %d명 (신규 %d, 기존 %d)"),
		Trials, ProjectIndex, DirectionValue, BalvGateEmpCount, NewlySeated, AlreadySeated);

	CheatWorld->GetTimerManager().SetTimer(
		BalvGatePollTimerHandle, this, &UCGCheatManager::BalvGatePoll, BalvGatePollInterval, true);

	BalvGateStartTrial();
}

void UCGCheatManager::Balance_GateRunStop()
{
	if (BalvGateTrialsTotal <= 0)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Balance_GateRunStop] 진행 중인 실행 없음"));
		return;
	}
	BalvGateFinish(TEXT("사용자 중단"));
}

void UCGCheatManager::BalvGateStartTrial()
{
	UWorld* CheatWorld = GetWorld();
	UOfficeStageProgressManager* StageMgr = CheatWorld ? CheatWorld->GetSubsystem<UOfficeStageProgressManager>() : nullptr;
	if (!StageMgr)
	{
		BalvGateFinish(TEXT("StageProgressManager 소실"));
		return;
	}

	BalvGateTrialElapsed = 0.0f;
	bBalvGateTimerSeen = false;
	BalvGateTypingPeak = 0;
	BalvGateDeskPeak = 0;

	// LaunchDevelopFromRow 가 SelectProject → Stage 모드 통지 → 타이머 점화까지 한 번에 태운다.
	const EDevelopStartResult StartResult = StageMgr->StartSelfDevelopFromProject(
		BalvGateProjectIndex, static_cast<EProjectDirection>(BalvGateDirectionValue), FText::GetEmpty());

	// 실패를 여기서 잡지 않으면 폴링이 무한히 돈다.
	if (StartResult != EDevelopStartResult::Success)
	{
		switch (StartResult)
		{
		case EDevelopStartResult::NoIndustry:
			BalvGateFinish(TEXT("착수 실패 — 산업 미확인 (Game 산업 빌딩에서 진입했는지 확인)"));
			break;
		default:
		{
			const FString Msg = FString::Printf(TEXT("착수 실패 — 프로젝트 행 없음 (idx=%d)"), BalvGateProjectIndex);
			BalvGateFinish(*Msg);
			break;
		}
		}
	}
}

void UCGCheatManager::BalvGatePoll()
{
	UWorld* CheatWorld = GetWorld();
	UOfficeStageProgressManager* StageMgr = CheatWorld ? CheatWorld->GetSubsystem<UOfficeStageProgressManager>() : nullptr;
	if (!StageMgr)
	{
		BalvGateFinish(TEXT("월드/StageProgressManager 소실"));
		return;
	}

	// 다음 판은 종료와 같은 프레임이 아니라 한 틱 뒤에 건다 — EndCurrentStage 가 직원을 Idle(배회)로 돌리고
	// 바로 Stage 로 다시 부르면 착석 전이가 같은 프레임에 겹쳐 상태가 꼬일 수 있다.
	if (bBalvGateNeedStart)
	{
		bBalvGateNeedStart = false;
		BalvGateStartTrial();
		return;
	}

	// 이벤트는 첫 선택지로 자동 해소해 무탭 측정의 기준선을 유지한다.
	if (StageMgr->IsEventPaused())
	{
		StageMgr->HandleEventChoice(0);
	}

	const FStageProgressData& Data = StageMgr->GetProgressData();
	if (Data.bIsTimerRunning)
	{
		bBalvGateTimerSeen = true;
	}

	// 이 판에서 실제 기여 조건(책상 배정 + Typing)을 만족한 인원의 최대치를 추적한다.
	// EmployeeBehaviorComponent::SpawnScoreFloatingText 의 게이트와 같은 조건이라, 이 값이 0 이면 점수가 0인 게 당연하다.
	{
		TArray<AOfficeworker*> PollWorkers;
		GatherOfficeworkers(CheatWorld, PollWorkers);
		int32 DeskNow = 0;
		int32 TypingNow = 0;
		for (const AOfficeworker* Worker : PollWorkers)
		{
			if (!Worker || Worker->bIsPortraitMode || !Worker->BehaviorComponent)
			{
				continue;
			}
			if (Worker->GetAssignedWorkstation() == nullptr)
			{
				continue;
			}
			++DeskNow;
			if (Worker->BehaviorComponent->GetBehaviorMode() == EEmployeeBehaviorMode::Stage
				&& Worker->BehaviorComponent->GetState() == EEmployeeState::Typing)
			{
				++TypingNow;
			}
		}
		BalvGateDeskPeak = FMath::Max(BalvGateDeskPeak, DeskNow);
		BalvGateTypingPeak = FMath::Max(BalvGateTypingPeak, TypingNow);
	}

	BalvGateTrialElapsed += BalvGatePollInterval;
	// 예산은 넉넉히 — 그래도 상한을 두는 이유는 모달 해소가 실패해도 30판이 영원히 안 끝나면 안 되기 때문.
	const float TrialBudget = FMath::Max(60.0f, StageMgr->GetTotalDuration() * 3.0f + 30.0f);
	const bool bTimedOut = (BalvGateTrialElapsed > TrialBudget);

	if (!bTimedOut && !(bBalvGateTimerSeen && !Data.bIsTimerRunning))
	{
		return;
	}

	// 화면을 보는 사람이 "책상에 앉지도 않았는데 측정한다" 고 지적한 사고(2026-08-02)를 데이터로 못 숨기게,
	// 이 판에서 **실제로 책상 앞에서 타이핑한 인원 최대치**를 같이 싣는다. typing 이 0/작으면 그 판은 무효 표본이다.
	EmitBalv(FString::Printf(TEXT("GateRun idx=%d pass=%d q=%.4f grade=%s emp=%d typing=%d desk=%d timeout=%d"),
		BalvGateTrialIndex,
		Data.MeetsMinimumClearScore() ? 1 : 0,
		Data.CalculateQualityScore(),
		*QualityGradeToAlphabetString(Data.CalculateQualityGrade()),
		BalvGateEmpCount,
		BalvGateTypingPeak,
		BalvGateDeskPeak,
		bTimedOut ? 1 : 0));

	StageMgr->EndCurrentStage();
	++BalvGateTrialIndex;

	if (BalvGateTrialIndex >= BalvGateTrialsTotal)
	{
		BalvGateFinish(nullptr);
		return;
	}
	bBalvGateNeedStart = true;
}

void UCGCheatManager::BalvGateFinish(const TCHAR* AbortReason)
{
	if (UWorld* CheatWorld = GetWorld())
	{
		CheatWorld->GetTimerManager().ClearTimer(BalvGatePollTimerHandle);
	}

	if (AbortReason)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:Balance_GateRun] 중단 (%d/%d판): %s"),
			BalvGateTrialIndex, BalvGateTrialsTotal, AbortReason);
	}

	// 완주든 중단이든 총계를 낸다 — 하네스가 통과율 분모로 쓸 "실제 완주 판수" 를 알아야 한다.
	// (req 와 n 이 다르면 부분 실행 — 파서가 그걸 보고 판단한다.)
	EmitBalv(FString::Printf(TEXT("GateRunDone n=%d req=%d emp=%d proj=%d dir=%d"),
		BalvGateTrialIndex, BalvGateTrialsTotal, BalvGateEmpCount, BalvGateProjectIndex, BalvGateDirectionValue));

	BalvGateTrialsTotal = 0;
	BalvGateTrialIndex = 0;
	BalvGateTrialElapsed = 0.0f;
	bBalvGateTimerSeen = false;
	bBalvGateNeedStart = false;
}

void UCGCheatManager::ClockOffset(int64 Seconds)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	UGameClockSubsystem* Clock = GI ? GI->GetSubsystem<UGameClockSubsystem>() : nullptr;
	if (!Clock)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:ClockOffset] GameClockSubsystem not found"));
		return;
	}
	Clock->SetDebugOffsetSeconds(Clock->GetDebugOffsetSeconds() + Seconds);
	UE_LOG(LogCGCheat, Log, TEXT("[Cheat:ClockOffset] offset=%lld day=%s week=%s"), Clock->GetDebugOffsetSeconds(), *Clock->GetDayKey(), *Clock->GetWeekKey());
}

void UCGCheatManager::ClockStatus()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	UGameClockSubsystem* Clock = GI ? GI->GetSubsystem<UGameClockSubsystem>() : nullptr;
	if (!Clock)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:ClockStatus] GameClockSubsystem not found"));
		return;
	}
	UE_LOG(LogCGCheat, Log, TEXT("[Cheat:ClockStatus] valid=%d synced=%d lastSync=%lld now=%lld day=%s week=%s dayRoll=%s weekRoll=%s offset=%lld"),
		Clock->IsServerTimeValid() ? 1 : 0, Clock->HasSyncedOnce() ? 1 : 0, Clock->GetLastSyncUnix(), Clock->GetServerNowUnix(),
		*Clock->GetDayKey(), *Clock->GetWeekKey(),
		*FGameClockRules::FormatCountdown(Clock->GetSecondsUntilDayRoll()), *FGameClockRules::FormatCountdown(Clock->GetSecondsUntilWeekRoll()),
		Clock->GetDebugOffsetSeconds());
	// 채택하지 않은 샘플도 찍는다 ― 단조 규칙이 뒤로 간 샘플을 버렸는지 출처와 함께 본다
	UE_LOG(LogCGCheat, Log, TEXT("[Cheat:ClockStatus] lastSample=%lld src=%s"),
		Clock->GetLastSampleUnix(), Clock->GetLastSampleSource().IsEmpty() ? TEXT("none") : *Clock->GetLastSampleSource());
}

void UCGCheatManager::SessionStatus()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	const UPlayerSessionSubsystem* Session = GI ? GI->GetSubsystem<UPlayerSessionSubsystem>() : nullptr;
	if (!Session)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:SessionStatus] PlayerSessionSubsystem not found"));
		return;
	}
	UE_LOG(LogCGCheat, Log, TEXT("[Cheat:SessionStatus] %s"), *Session->DescribeStateForDebug());
}

#if !UE_BUILD_SHIPPING
namespace CGRGoogleProbe
{
	const TCHAR* const ProbeAuthIniSection = TEXT("/Script/CompanyGrowthRenewal.FirebaseAuthSubsystem");

	FString SerializeProbeJson(const TSharedRef<FJsonObject>& JsonObject)
	{
		FString Serialized;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Serialized);
		FJsonSerializer::Serialize(JsonObject, Writer);
		return Serialized;
	}

	// 설정 오류의 1순위 원인을 같은 줄에 적는다 ― 실기기 logcat 만 보고 바로 고칠 수 있게
	const TCHAR* DescribeIdpFailure(const FString& Message)
	{
		if (Message.StartsWith(TEXT("INVALID_IDP_RESPONSE")))
		{
			return TEXT("Google 토큰의 aud 가 이 Firebase 프로젝트의 웹 클라이언트 ID 와 다르다 ― GoogleServerClientId 확인");
		}
		if (Message.StartsWith(TEXT("OPERATION_NOT_ALLOWED")))
		{
			return TEXT("Firebase 콘솔 Authentication 에서 Google 제공자가 꺼져 있다");
		}
		if (Message.StartsWith(TEXT("API_KEY")) || Message.Contains(TEXT("API key")))
		{
			return TEXT("WebApiKey 가 거부됐다 ― 키 제한(Android 앱 제한 등) 확인");
		}
		return TEXT("-");
	}

	// 삭제 여부를 가르는 판정이라 읽지 못하면 admin 으로 본다
	bool MayCarryAdminClaim(const FString& FirebaseIdToken)
	{
		TArray<FString> Parts;
		FirebaseIdToken.ParseIntoArray(Parts, TEXT("."), /*bCullEmpty=*/false);
		if (Parts.Num() != 3)
		{
			return true;
		}

		TArray<uint8> PayloadBytes;
		if (!FBase64::Decode(Parts[1], PayloadBytes, EBase64Mode::UrlSafe) || PayloadBytes.Num() == 0)
		{
			return true;
		}

		const FUTF8ToTCHAR PayloadText(reinterpret_cast<const ANSICHAR*>(PayloadBytes.GetData()), PayloadBytes.Num());
		const FString PayloadJson(PayloadText.Length(), PayloadText.Get());

		TSharedPtr<FJsonObject> Payload;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(PayloadJson);
		if (!FJsonSerializer::Deserialize(Reader, Payload) || !Payload.IsValid())
		{
			return true;
		}

		return Payload->HasField(TEXT("admin"));
	}

	void DeleteProbeUser(const FString& WebApiKey, const FString& FirebaseIdToken, const FString& LocalIdShort)
	{
		const TSharedRef<FJsonObject> JsonBody = MakeShared<FJsonObject>();
		JsonBody->SetStringField(TEXT("idToken"), FirebaseIdToken);

		FCloudRequest Request;
		Request.Verb = TEXT("POST");
		Request.AbsoluteUrl = FString::Printf(TEXT("https://identitytoolkit.googleapis.com/v1/accounts:delete?key=%s"), *WebApiKey);
		Request.Body = SerializeProbeJson(JsonBody);
		Request.Tag = TEXT("GoogleProbe");
		Request.Action = TEXT("accounts:delete");

		FCloudHttp::Send(Request, [LocalIdShort](const FCloudResponse& Response)
		{
			if (Response.bOk)
			{
				UE_LOG(LogCGCheat, Log, TEXT("[GoogleProbe] cleanup ok — 이번 호출로 생긴 Firebase 사용자 삭제 localId=%s…"), *LocalIdShort);
				return;
			}
			UE_LOG(LogCGCheat, Error,
				TEXT("[GoogleProbe] cleanup FAIL http=%d msg=%s — Firebase 콘솔 Authentication 에서 localId=%s… (방금 만든 Google 사용자)를 직접 지울 것"),
				Response.HttpStatus, *Response.Message, *LocalIdShort);
		});
	}

	void SignInWithIdp(const FString& WebApiKey, const FString& GoogleIdToken)
	{
		const TSharedRef<FJsonObject> JsonBody = MakeShared<FJsonObject>();
		JsonBody->SetStringField(TEXT("postBody"),
			FString::Printf(TEXT("id_token=%s&providerId=google.com"), *FGenericPlatformHttp::UrlEncode(GoogleIdToken)));
		JsonBody->SetStringField(TEXT("requestUri"), TEXT("http://localhost"));
		JsonBody->SetBoolField(TEXT("returnSecureToken"), true);
		JsonBody->SetBoolField(TEXT("returnIdpCredential"), true);

		FCloudRequest Request;
		Request.Verb = TEXT("POST");
		Request.AbsoluteUrl = FString::Printf(TEXT("https://identitytoolkit.googleapis.com/v1/accounts:signInWithIdp?key=%s"), *WebApiKey);
		Request.Body = SerializeProbeJson(JsonBody);
		Request.Tag = TEXT("GoogleProbe");
		Request.Action = TEXT("signInWithIdp");

		FCloudHttp::Send(Request, [WebApiKey](const FCloudResponse& Response)
		{
			if (!Response.bOk || !Response.Root.IsValid())
			{
				UE_LOG(LogCGCheat, Error, TEXT("[GoogleProbe] FAIL signInWithIdp http=%d msg=%s hint=%s"),
					Response.HttpStatus, *Response.Message, DescribeIdpFailure(Response.Message));
				return;
			}

			// 연결 충돌 등은 200 + errorMessage 로도 온다(설계서 §3.4) ― 성공으로 읽지 않는다
			FString ErrorMessage;
			if (Response.Root->TryGetStringField(TEXT("errorMessage"), ErrorMessage) && !ErrorMessage.IsEmpty())
			{
				UE_LOG(LogCGCheat, Error, TEXT("[GoogleProbe] FAIL signInWithIdp http=200 errorMessage=%s"), *ErrorMessage);
				return;
			}

			FString LocalId;
			FString FirebaseIdToken;
			FString ProviderId;
			bool bIsNewUser = false;
			Response.Root->TryGetStringField(TEXT("localId"), LocalId);
			Response.Root->TryGetStringField(TEXT("idToken"), FirebaseIdToken);
			Response.Root->TryGetStringField(TEXT("providerId"), ProviderId);
			Response.Root->TryGetBoolField(TEXT("isNewUser"), bIsNewUser);

			if (LocalId.IsEmpty())
			{
				UE_LOG(LogCGCheat, Error, TEXT("[GoogleProbe] FAIL signInWithIdp — 200 인데 localId 가 없다"));
				return;
			}

			const FString LocalIdShort = LocalId.Left(8);
			UE_LOG(LogCGCheat, Log, TEXT("[GoogleProbe] OK signInWithIdp localId=%s… isNewUser=%d provider=%s"),
				*LocalIdShort, bIsNewUser ? 1 : 0, ProviderId.IsEmpty() ? TEXT("-") : *ProviderId);

			// 이미 있던 사용자는 실플레이어·운영자 계정일 수 있다 ― 프로브가 만든 것만 치운다
			if (!bIsNewUser)
			{
				UE_LOG(LogCGCheat, Warning, TEXT("[GoogleProbe] 기존 Firebase 사용자 — 삭제하지 않음 localId=%s… (다음 확인은 처음 쓰는 Google 계정으로)"),
					*LocalIdShort);
				return;
			}
			if (FirebaseIdToken.IsEmpty())
			{
				UE_LOG(LogCGCheat, Error, TEXT("[GoogleProbe] cleanup 불가 — idToken 이 없다. Firebase 콘솔에서 localId=%s… 를 직접 지울 것"),
					*LocalIdShort);
				return;
			}
			if (MayCarryAdminClaim(FirebaseIdToken))
			{
				UE_LOG(LogCGCheat, Warning, TEXT("[GoogleProbe] admin 클레임(또는 판독 실패) — 삭제하지 않음 localId=%s…"), *LocalIdShort);
				return;
			}

			DeleteProbeUser(WebApiKey, FirebaseIdToken, LocalIdShort);
		});
	}
}
#endif

void UCGCheatManager::AuthGoogleProbe()
{
#if !UE_BUILD_SHIPPING
	// 실제 로그인 경로와 같은 차단 조건을 지킨다(설계서 §2 Identity Toolkit 호출)
	if (UCGDevSettings::IsOfflineMode())
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[GoogleProbe] skipped — CG Dev 로컬 모드라 온라인 요청을 보내지 않는다"));
		return;
	}
	if (CGR::CF1CaptureSavePolicy::ShouldSuppressOnlineRequests(FCommandLine::Get(), FPaths::ProjectSavedDir()))
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[GoogleProbe] skipped — CF1 캡처 격리 중"));
		return;
	}

	FString ServerClientId;
	FString WebApiKey;
	if (GConfig)
	{
		GConfig->GetString(CGRGoogleProbe::ProbeAuthIniSection, TEXT("GoogleServerClientId"), ServerClientId, GGameIni);
		GConfig->GetString(CGRGoogleProbe::ProbeAuthIniSection, TEXT("WebApiKey"), WebApiKey, GGameIni);
	}
	if (ServerClientId.IsEmpty())
	{
		UE_LOG(LogCGCheat, Error, TEXT("[GoogleProbe] GoogleServerClientId 미설정 — DefaultGame.ini [%s] GoogleServerClientId=\"<웹 클라이언트 ID>\""),
			CGRGoogleProbe::ProbeAuthIniSection);
		return;
	}
	if (WebApiKey.IsEmpty())
	{
		UE_LOG(LogCGCheat, Error, TEXT("[GoogleProbe] WebApiKey 미설정 — DefaultGame.ini [%s] WebApiKey"), CGRGoogleProbe::ProbeAuthIniSection);
		return;
	}
	if (FGoogleSignInBridge::IsRequestInFlight())
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[GoogleProbe] skipped — 이전 계정 선택 창이 아직 열려 있다"));
		return;
	}

	UE_LOG(LogCGCheat, Log, TEXT("[GoogleProbe] start — 계정 선택 창 요청 (serverClientId len=%d)"), ServerClientId.Len());

	// 창이 떠 있는 동안 맵이 바뀌어 치트 매니저가 사라질 수 있다 ― this 를 잡지 않는다
	FGoogleSignInBridge::RequestIdToken(ServerClientId, [WebApiKey](const FGoogleIdTokenResult& Result)
	{
		if (!Result.bOk)
		{
			UE_LOG(LogCGCheat, Error, TEXT("[GoogleProbe] FAIL id token kind=%s msg=%s"), LexToString(Result.ErrorKind), *Result.Message);
			return;
		}
		UE_LOG(LogCGCheat, Log, TEXT("[GoogleProbe] OK id token len=%d"), Result.IdToken.Len());
		CGRGoogleProbe::SignInWithIdp(WebApiKey, Result.IdToken);
	});
#endif
}

void UCGCheatManager::AuthStatus()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	const UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
	if (!AuthMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:AuthStatus] FirebaseAuthSubsystem not found"));
		return;
	}
	const USaveLoadManager* SaveMgr = GI->GetSubsystem<USaveLoadManager>();
	UE_LOG(LogCGCheat, Log, TEXT("[Cheat:AuthStatus] %s"), *AuthMgr->DescribeStatusForDebug());
	if (SaveMgr)
	{
		const FString& Owner = SaveMgr->GetConfirmedOwnerPid();
		UE_LOG(LogCGCheat, Log, TEXT("[Cheat:AuthStatus] save owner=%s held=%d switchFrozen=%d slotReadBlocked=%d"),
			Owner.IsEmpty() ? TEXT("-") : *Owner.Left(8),
			SaveMgr->IsOwnershipHeld() ? 1 : 0, SaveMgr->IsAccountSwitchFrozen() ? 1 : 0, SaveMgr->IsSlotReadBlocked() ? 1 : 0);
	}
	if (const UCloudSaveSubsystem* CloudSave = GI->GetSubsystem<UCloudSaveSubsystem>())
	{
		UE_LOG(LogCGCheat, Log, TEXT("[Cheat:AuthStatus] cloud %s"), *CloudSave->DescribeStatusForDebug());
	}
}

void UCGCheatManager::AuthForgetToken()
{
#if !UE_BUILD_SHIPPING
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (UFirebaseAuthSubsystem* AuthMgr = GI ? GI->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr)
	{
		AuthMgr->DevForgetStoredToken();
	}
	else
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:AuthForgetToken] FirebaseAuthSubsystem not found"));
	}
#endif
}

void UCGCheatManager::CloudSaveNow()
{
#if !UE_BUILD_SHIPPING
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	UCloudSaveSubsystem* CloudSave = GI ? GI->GetSubsystem<UCloudSaveSubsystem>() : nullptr;
	if (!CloudSave)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:CloudSaveNow] CloudSaveSubsystem not found"));
		return;
	}
	UE_LOG(LogCGCheat, Log, TEXT("[Cheat:CloudSaveNow] %s"), *CloudSave->DescribeStatusForDebug());
	const bool bSent = CloudSave->RequestUploadNow(TEXT("cheat"));
	UE_LOG(LogCGCheat, Log, TEXT("[Cheat:CloudSaveNow] sent=%d ― 결과는 [CloudSave] upload ok|skip|fail 줄"), bSent ? 1 : 0);
#endif
}

void UCGCheatManager::QuestReport(const FString& CounterName, int64 Amount)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	UQuestSubsystem* QuestMgr = GI ? GI->GetSubsystem<UQuestSubsystem>() : nullptr;
	if (!QuestMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:QuestReport] QuestSubsystem not found"));
		return;
	}
	const int64 Value = StaticEnum<EQuestCounter>()->GetValueByNameString(CounterName);
	if (Value == INDEX_NONE)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:QuestReport] unknown counter '%s' (EQuestCounter 이름을 그대로 쓸 것)"), *CounterName);
		return;
	}
	QuestMgr->ReportCounter(static_cast<EQuestCounter>(Value), Amount);
	UE_LOG(LogCGCheat, Log, TEXT("[Cheat:QuestReport] %s +%lld"), *CounterName, Amount);
}

void UCGCheatManager::QuestReset()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (UQuestSubsystem* QuestMgr = GI ? GI->GetSubsystem<UQuestSubsystem>() : nullptr)
	{
		QuestMgr->DevReset();
		UE_LOG(LogCGCheat, Log, TEXT("[Cheat:QuestReset] done"));
	}
}

void UCGCheatManager::QuestStatus()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	UQuestSubsystem* QuestMgr = GI ? GI->GetSubsystem<UQuestSubsystem>() : nullptr;
	if (!QuestMgr) return;
	const EQuestPeriod Periods[] = { EQuestPeriod::Daily, EQuestPeriod::Weekly, EQuestPeriod::Lifetime };
	for (EQuestPeriod P : Periods)
	{
		TArray<FQuestEntry> Entries;
		QuestMgr->GetEntries(P, Entries);
		UE_LOG(LogCGCheat, Log, TEXT("[Cheat:QuestStatus] period=%d rows=%d"), static_cast<int32>(P), Entries.Num());
		for (const FQuestEntry& E : Entries)
		{
			UE_LOG(LogCGCheat, Log, TEXT("  %s state=%d %lld/%lld"), *E.QuestID.ToString(), static_cast<int32>(E.State), E.Current, E.Target);
		}
	}
}

void UCGCheatManager::AttendClaim()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	UAttendanceSubsystem* AttendMgr = GI ? GI->GetSubsystem<UAttendanceSubsystem>() : nullptr;
	if (!AttendMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:AttendClaim] AttendanceSubsystem not found"));
		return;
	}
	const bool bClaimed = AttendMgr->ClaimToday();
	UE_LOG(LogCGCheat, Log, TEXT("[Cheat:AttendClaim] claimed=%d day=%d total=%d"),
		bClaimed ? 1 : 0, AttendMgr->GetCycleDay(), AttendMgr->GetTotalDays());
}

void UCGCheatManager::AttendReset()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (UAttendanceSubsystem* AttendMgr = GI ? GI->GetSubsystem<UAttendanceSubsystem>() : nullptr)
	{
		AttendMgr->DevReset();
		UE_LOG(LogCGCheat, Log, TEXT("[Cheat:AttendReset] done"));
	}
}

void UCGCheatManager::AttendStatus()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	UAttendanceSubsystem* AttendMgr = GI ? GI->GetSubsystem<UAttendanceSubsystem>() : nullptr;
	if (!AttendMgr) return;
	UE_LOG(LogCGCheat, Log, TEXT("[Cheat:AttendStatus] canClaim=%d nextDay=%d cycleDay=%d total=%d"),
		AttendMgr->CanClaimToday() ? 1 : 0, AttendMgr->GetNextDay(), AttendMgr->GetCycleDay(), AttendMgr->GetTotalDays());
}

void UCGCheatManager::MailSend(int32 DiamondAmount)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	UMailboxSubsystem* MailMgr = GI ? GI->GetSubsystem<UMailboxSubsystem>() : nullptr;
	if (!MailMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:MailSend] MailboxSubsystem not found"));
		return;
	}
	TArray<FMissionReward> Rewards;
	FMissionReward Gem;
	Gem.ResourceType = EResourceType::Diamond;
	Gem.Amount = DiamondAmount;
	Rewards.Add(Gem);
	FMissionReward Ticket;
	Ticket.ItemType = EItemType::RecruitTicketNormal;
	Ticket.ItemAmount = 5;
	Rewards.Add(Ticket);
	MailMgr->AddSystemMail(FText::FromString(TEXT("테스트 우편")), FText::FromString(TEXT("치트로 보낸 테스트 우편입니다.")), Rewards, 7);
	UE_LOG(LogCGCheat, Log, TEXT("[Cheat:MailSend] diamond=%d count=%d"), DiamondAmount, MailMgr->GetUnclaimedCount());
}

void UCGCheatManager::MailClear()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	if (UMailboxSubsystem* MailMgr = GI ? GI->GetSubsystem<UMailboxSubsystem>() : nullptr)
	{
		MailMgr->DevClear();
		UE_LOG(LogCGCheat, Log, TEXT("[Cheat:MailClear] done"));
	}
}

void UCGCheatManager::MailStatus()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	UMailboxSubsystem* MailMgr = GI ? GI->GetSubsystem<UMailboxSubsystem>() : nullptr;
	if (!MailMgr) return;
	UE_LOG(LogCGCheat, Log, TEXT("[Cheat:MailStatus] count=%d"), MailMgr->GetUnclaimedCount());
	for (const FMailEntry& E : MailMgr->GetMails())
	{
		UE_LOG(LogCGCheat, Log, TEXT("  %s rewards=%d expire=%s"), *E.Title.ToString(), E.Rewards.Num(),
			*FDateTime::FromUnixTimestamp(E.ExpireUnix).ToString());
	}
}

void UCGCheatManager::LiveOpsRefresh()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	ULiveOpsSubsystem* LiveOpsMgr = GI ? GI->GetSubsystem<ULiveOpsSubsystem>() : nullptr;
	if (!LiveOpsMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:LiveOpsRefresh] LiveOpsSubsystem not found"));
		return;
	}
	LiveOpsMgr->RefreshFromServer(/*bForce=*/true);
	UE_LOG(LogCGCheat, Log, TEXT("[Cheat:LiveOpsRefresh] requested"));
}

void UCGCheatManager::EventPoints(const FString& EventId, int64 Amount)
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	ULiveOpsSubsystem* LiveOpsMgr = GI ? GI->GetSubsystem<ULiveOpsSubsystem>() : nullptr;
	if (!LiveOpsMgr)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:EventPoints] LiveOpsSubsystem not found"));
		return;
	}
	if (!LiveOpsMgr->DevAddEventPoints(EventId, Amount))
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:EventPoints] '%s' 는 활성 수집 이벤트가 아닙니다"), *EventId);
		return;
	}
	UE_LOG(LogCGCheat, Log, TEXT("[Cheat:EventPoints] %s +%lld points=%lld"), *EventId, Amount,
		LiveOpsMgr->GetEventProgress(EventId).Points);
}

void UCGCheatManager::EventStatus()
{
	UCGGameInstance* GI = UCGGameInstance::GetInstance();
	ULiveOpsSubsystem* LiveOpsMgr = GI ? GI->GetSubsystem<ULiveOpsSubsystem>() : nullptr;
	if (!LiveOpsMgr) return;
	TArray<FLiveOpsEventDef> Active;
	LiveOpsMgr->GetActiveEvents(Active);
	TArray<FLiveOpsNoticeDef> AllNotices;
	LiveOpsMgr->GetNotices(AllNotices);
	int32 Unread = 0;
	for (const FLiveOpsNoticeDef& N : AllNotices)
	{
		if (!LiveOpsMgr->IsNoticeRead(N.Id)) ++Unread;
	}
	UE_LOG(LogCGCheat, Log, TEXT("[Cheat:EventStatus] active=%d hotTime=%.2f notices=%d unread=%d"),
		Active.Num(), LiveOpsMgr->GetRevenueMultiplierNow(), AllNotices.Num(), Unread);
	for (const FLiveOpsEventDef& Def : Active)
	{
		const FLiveOpsEventProgress Progress = LiveOpsMgr->GetEventProgress(Def.Id);
		FString Milestones;
		for (int32 Index = 0; Index < Def.Milestones.Num(); ++Index)
		{
			const bool bClaimed = Progress.ClaimedMilestones.Contains(Index);
			const bool bClaimable = FLiveOpsRules::IsMilestoneClaimable(Progress, Def, Index);
			Milestones += FString::Printf(TEXT(" [%d]%lld%s"), Index, Def.Milestones[Index].Threshold,
				bClaimed ? TEXT("claimed") : (bClaimable ? TEXT("claimable") : TEXT("locked")));
		}
		UE_LOG(LogCGCheat, Log, TEXT("  %s type=%d points=%lld%s"), *Def.Id, static_cast<int32>(Def.Type), Progress.Points, *Milestones);
	}
}

// ========== 카메라 측정 (맵 무관) ==========

void UCGCheatManager::CamInfo()
{
	APlayerController* PC = GetOuterAPlayerController();
	APlayerCamera* Cam = PC ? Cast<APlayerCamera>(PC->GetPawn()) : nullptr;
	UMovementInputHandler* Handler = Cam ? Cam->MovementInputHandler.Get() : nullptr;
	if (!Cam || !Handler || !Cam->SpringArm || !Cam->CameraComponent)
	{
		UE_LOG(LogCGCheat, Warning, TEXT("[Cheat:CamInfo] APlayerCamera 계열을 possess 한 상태여야 함"));
		return;
	}

	// 팔길이 ≠ 카메라 거리: SocketOffset.X 가 카메라를 팔 끝에서 한 번 더 뒤로 민다
	const float Arm = Cam->SpringArm->TargetArmLength;
	const float PullBack = -Cam->SpringArm->SocketOffset.X;
	const float CameraDistance = Arm + PullBack;

	// 수직 화각 ≠ FieldOfView: MaintainYFOV 에서 tan(v/2) = tan(h/2) / CameraAspectRatio
	const FZoomRigParams Rig = Handler->GetZoomRigParams();
	const float HorizontalFOV = Cam->CameraComponent->FieldOfView;
	const float VerticalHalfTan = CameraFramingMath::VerticalHalfTangent(HorizontalFOV, Rig.CameraAspectRatio);
	const float VerticalFOV = 2.f * FMath::RadiansToDegrees(FMath::Atan(VerticalHalfTan));

	int32 ViewportX = 0;
	int32 ViewportY = 0;
	PC->GetViewportSize(ViewportX, ViewportY);
	const float ViewportAspect = (ViewportY > 0) ? static_cast<float>(ViewportX) / static_cast<float>(ViewportY) : (16.f / 9.f);

	const float VisibleHeight = 2.f * CameraDistance * VerticalHalfTan;
	const float VisibleWidth = VisibleHeight * ViewportAspect;
	const float Pitch = Cam->SpringArm->GetRelativeRotation().Pitch;

	UE_LOG(LogCGCheat, Warning,
		TEXT("[Cheat:CamInfo] arm=%.0f +후퇴%.0f = 카메라거리 %.0f cm (%.0fm) | hFOV=%.1f vFOV=%.1f | pitch=%.1f | 보이는구역 %.0f x %.0f m | 줌범위 %.0f~%.0f (카메라 %.0f~%.0f m) | viewport %dx%d"),
		Arm, PullBack, CameraDistance, CameraDistance / 100.f,
		HorizontalFOV, VerticalFOV, Pitch,
		VisibleWidth / 100.f, VisibleHeight / 100.f,
		Handler->MinZoomDistance, Handler->MaxZoomDistance,
		(Handler->MinZoomDistance + PullBack) / 100.f, (Handler->MaxZoomDistance + PullBack) / 100.f,
		ViewportX, ViewportY);
}
