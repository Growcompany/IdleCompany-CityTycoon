// 공용 확률 창 WBP 8벌을 DT_WidgetClass 에 넣는다 (에디터 전용 콘솔 명령).
//
// 왜 파이썬이 아닌가: 이 표의 JSON 왕복은 전체 교체라 이름이 폐기된 raw enum 행이 0 으로 정규화돼 죽는다(플레이북 §0.4.1).
// 대상 행만 AddRow 하고 나머지는 구조체 비교로 불변을 증명한다 (EquipmentGachaWidgetTableAuthoring 과 같은 계약).
//
//   CGR.ProbabilityInfo.RegisterWidgets
//
// 보고서 = Saved/ProbabilityInfo/widget_native_merge.json

#if WITH_EDITOR

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Engine/DataTable.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Table/WidgetDataTable.h"
#include "UI/Element/ProbabilityInfo/ProbabilityGradeCellWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityGroupHeaderWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityItemRowWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityMatrixCellWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityPityRowWidget.h"
#include "UI/Element/ProbabilityInfo/ProbabilityTabButtonWidget.h"
#include "UI/Panel/ProbabilityInfo/ProbabilityInfoPanelWidget.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace CGRProbabilityInfoWidgetTableAuthoring
{
	static const TCHAR* TableAssetPath = TEXT("/Game/CompanyGrowth/Table/UI/DT_WidgetClass.DT_WidgetClass");

	struct FTargetRow
	{
		const TCHAR* RowName;
		EWidgetType Type;
		const TCHAR* ClassPath;
		UClass* (*ExpectedParent)();
	};

	static UClass* PanelParent() { return UProbabilityInfoPanelWidget::StaticClass(); }
	static UClass* TabParent() { return UProbabilityTabButtonWidget::StaticClass(); }
	static UClass* CellParent() { return UProbabilityGradeCellWidget::StaticClass(); }
	static UClass* HeaderParent() { return UProbabilityGroupHeaderWidget::StaticClass(); }
	static UClass* ItemParent() { return UProbabilityItemRowWidget::StaticClass(); }
	static UClass* PityParent() { return UProbabilityPityRowWidget::StaticClass(); }
	static UClass* MatrixParent() { return UProbabilityMatrixCellWidget::StaticClass(); }

	static const FTargetRow TargetRows[] = {
		{ TEXT("ProbabilityInfoPanelWidget"), EWidgetType::ProbabilityInfoPanel,
			TEXT("/Game/CompanyGrowth/UI/Panels/Common/UI_ProbabilityInfoPanel.UI_ProbabilityInfoPanel_C"), &PanelParent },
		{ TEXT("ProbabilityTabButtonWidget"), EWidgetType::ProbabilityTabButton,
			TEXT("/Game/CompanyGrowth/UI/Elements/ProbabilityInfo/UIE_ProbabilityTabButton.UIE_ProbabilityTabButton_C"), &TabParent },
		{ TEXT("ProbabilityGradeCellWidget"), EWidgetType::ProbabilityGradeCell,
			TEXT("/Game/CompanyGrowth/UI/Elements/ProbabilityInfo/UIE_ProbabilityGradeCell.UIE_ProbabilityGradeCell_C"), &CellParent },
		{ TEXT("ProbabilityGroupHeaderWidget"), EWidgetType::ProbabilityGroupHeader,
			TEXT("/Game/CompanyGrowth/UI/Elements/ProbabilityInfo/UIE_ProbabilityGroupHeader.UIE_ProbabilityGroupHeader_C"), &HeaderParent },
		{ TEXT("ProbabilityItemRowWidget"), EWidgetType::ProbabilityItemRow,
			TEXT("/Game/CompanyGrowth/UI/Elements/ProbabilityInfo/UIE_ProbabilityItemRow.UIE_ProbabilityItemRow_C"), &ItemParent },
		{ TEXT("ProbabilityPityRowWidget"), EWidgetType::ProbabilityPityRow,
			TEXT("/Game/CompanyGrowth/UI/Elements/ProbabilityInfo/UIE_ProbabilityPityRow.UIE_ProbabilityPityRow_C"), &PityParent },
		{ TEXT("ProbabilityRewardRowWidget"), EWidgetType::ProbabilityRewardRow,
			TEXT("/Game/CompanyGrowth/UI/Elements/ProbabilityInfo/UIE_ProbabilityRewardRow.UIE_ProbabilityRewardRow_C"), &ItemParent },
		{ TEXT("ProbabilityMatrixCellWidget"), EWidgetType::ProbabilityMatrixCell,
			TEXT("/Game/CompanyGrowth/UI/Elements/ProbabilityInfo/UIE_ProbabilityMatrixCell.UIE_ProbabilityMatrixCell_C"), &MatrixParent },
	};

	static bool WriteReport(const TSharedRef<FJsonObject>& Report, const FString& Filename)
	{
		FString Json;
		return FJsonSerializer::Serialize(Report, TJsonWriterFactory<>::Create(&Json))
			&& FFileHelper::SaveStringToFile(Json, *Filename, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}

	/** 이름이 폐기된 enum 도 원시 값으로 비교한다 — 문자열 변환을 거치지 않는다. */
	static bool RowsEqual(const FWidgetDataTable& A, const FWidgetDataTable& B)
	{
		return static_cast<uint8>(A.WidgetType) == static_cast<uint8>(B.WidgetType)
			&& FWidgetDataTable::StaticStruct()->CompareScriptStruct(&A, &B, 0);
	}

	static void RegisterWidgets(const TArray<FString>&)
	{
		const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ProbabilityInfo"));
		const FString ReportFilename = Directory / TEXT("widget_native_merge.json");
		TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
		Report->SetBoolField(TEXT("success"), false);
		Report->SetBoolField(TEXT("saved"), false);
		Report->SetBoolField(TEXT("other_rows_preserved"), false);
		Report->SetStringField(TEXT("error"), TEXT("operation_not_completed"));
		IFileManager::Get().MakeDirectory(*Directory, true);
		ON_SCOPE_EXIT { WriteReport(Report, ReportFilename); };

		if (!GEditor)
		{
			Report->SetStringField(TEXT("error"), TEXT("editor_only"));
			return;
		}
		UDataTable* Table = LoadObject<UDataTable>(nullptr, TableAssetPath);
		if (!Table)
		{
			Report->SetStringField(TEXT("error"), TEXT("table_not_found"));
			return;
		}
		// 이 에디터에 남은 미저장 편집(다른 세션의 JSON 채우기 등)까지 비교 기준이 되어 같이 저장되지 않게 한다
		if (Table->GetOutermost()->IsDirty())
		{
			Report->SetStringField(TEXT("error"), TEXT("table_has_unsaved_edits"));
			return;
		}

		// WBP 를 먼저 저장해야 한다 — 클래스 없이 행을 넣으면 확률 창이 조용히 안 열린다
		TMap<FName, UClass*> Classes;
		TArray<TSharedPtr<FJsonValue>> Missing;
		for (const FTargetRow& Target : TargetRows)
		{
			UClass* WidgetClass = LoadObject<UClass>(nullptr, Target.ClassPath);
			if (!WidgetClass || !WidgetClass->IsChildOf(Target.ExpectedParent()))
			{
				Missing.Add(MakeShared<FJsonValueString>(Target.ClassPath));
				continue;
			}
			Classes.Add(FName(Target.RowName), WidgetClass);
		}
		if (Missing.Num() > 0)
		{
			Report->SetArrayField(TEXT("missing_or_wrong_parent"), Missing);
			Report->SetStringField(TEXT("error"), TEXT("widget_blueprint_missing"));
			return;
		}

		TMap<FName, FWidgetDataTable> Before;
		for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
		{
			Before.Add(Pair.Key, *reinterpret_cast<FWidgetDataTable*>(Pair.Value));
		}
		Report->SetNumberField(TEXT("before_count"), Before.Num());

		// 같은 종류를 다른 이름의 행이 이미 쥐고 있으면 TableManager 가 어느 쪽을 쓸지 정해지지 않는다 — 넣지 않는다
		TArray<TSharedPtr<FJsonValue>> Conflicts;
		for (const FTargetRow& Target : TargetRows)
		{
			const FName TargetKey(Target.RowName);
			for (const TPair<FName, FWidgetDataTable>& Pair : Before)
			{
				if (Pair.Key != TargetKey && static_cast<uint8>(Pair.Value.WidgetType) == static_cast<uint8>(Target.Type))
				{
					Conflicts.Add(MakeShared<FJsonValueString>(Pair.Key.ToString()));
				}
			}
			if (const FWidgetDataTable* Existing = Before.Find(TargetKey))
			{
				const bool bSameType = static_cast<uint8>(Existing->WidgetType) == static_cast<uint8>(Target.Type);
				const bool bOurClass = !Existing->WidgetClass || Existing->WidgetClass == Classes[TargetKey];
				if (!bSameType || !bOurClass)
				{
					Conflicts.Add(MakeShared<FJsonValueString>(Target.RowName));
				}
			}
		}
		if (Conflicts.Num() > 0)
		{
			Report->SetArrayField(TEXT("conflicting_rows"), Conflicts);
			Report->SetStringField(TEXT("error"), TEXT("conflicting_rows_not_saved"));
			return;
		}

		TArray<TSharedPtr<FJsonValue>> Added;
		for (const FTargetRow& Target : TargetRows)
		{
			const FName TargetKey(Target.RowName);
			FWidgetDataTable Row = Before.Contains(TargetKey) ? Before[TargetKey] : FWidgetDataTable();
			Row.WidgetType = Target.Type;
			Row.WidgetClass = Classes[TargetKey];
			Table->AddRow(TargetKey, Row);
			Added.Add(MakeShared<FJsonValueString>(Target.RowName));
		}
		Report->SetArrayField(TEXT("registered_rows"), Added);

		// 대상 외 행이 한 줄도 안 움직였는지 — 이 표가 죽는 사고는 전부 여기서 났다
		bool bOthersPreserved = true;
		for (const TPair<FName, FWidgetDataTable>& Pair : Before)
		{
			if (Classes.Contains(Pair.Key)) continue;
			const FWidgetDataTable* Now = Table->FindRow<FWidgetDataTable>(Pair.Key, TEXT("ProbabilityInfoRegister"), false);
			if (!Now || !RowsEqual(*Now, Pair.Value)) { bOthersPreserved = false; break; }
		}
		bool bTargetsReadBack = true;
		for (const FTargetRow& Target : TargetRows)
		{
			const FWidgetDataTable* Now = Table->FindRow<FWidgetDataTable>(FName(Target.RowName), TEXT("ProbabilityInfoRegister"), false);
			bTargetsReadBack &= Now && Now->WidgetType == Target.Type && Now->WidgetClass == Classes[FName(Target.RowName)];
		}
		Report->SetNumberField(TEXT("after_count"), Table->GetRowMap().Num());
		Report->SetBoolField(TEXT("other_rows_preserved"), bOthersPreserved);
		Report->SetBoolField(TEXT("targets_read_back"), bTargetsReadBack);
		if (!bOthersPreserved || !bTargetsReadBack)
		{
			Report->SetStringField(TEXT("error"), TEXT("table_changed_unexpectedly_not_saved"));
			return;
		}

		UPackage* Package = Table->GetOutermost();
		Package->MarkPackageDirty();
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		// 기본값 GError 는 저장 실패(파일 잠김·읽기 전용)에서 에디터를 죽인다 ― 경고로 받고 false 를 보고한다
		SaveArgs.Error = GWarn;
		const FString FileName = FPackageName::LongPackageNameToFilename(
			Package->GetName(), FPackageName::GetAssetPackageExtension());
		const bool bSaved = UPackage::SavePackage(Package, nullptr, *FileName, SaveArgs);
		Report->SetBoolField(TEXT("saved"), bSaved);
		Report->SetBoolField(TEXT("success"), bSaved);
		Report->SetStringField(TEXT("error"), bSaved ? TEXT("") : TEXT("save_failed"));
		UE_LOG(LogTemp, Log, TEXT("[ProbabilityInfoWidgetTable] rows=%d saved=%d"), Table->GetRowMap().Num(), bSaved ? 1 : 0);
	}

	static FAutoConsoleCommand RegisterWidgetsCommand(
		TEXT("CGR.ProbabilityInfo.RegisterWidgets"),
		TEXT("Add the 8 shared probability-info widget rows to DT_WidgetClass; other rows are proven unchanged before saving."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&RegisterWidgets));
}

#endif
