#pragma once

#include "CoreMinimal.h"
#include "ProbabilityInfoTypes.generated.h"

class UTexture2D;

// 공용 확률 창이 받는 내용 묶음. 패널은 받은 것만 그리고, 값은 화면별 빌더가 각 매니저 공개 API 로 조립한다.
// 확률은 전부 % 단위, 음수 = 그 칸을 표시하지 않음.

USTRUCT()
struct COMPANYGROWTHRENEWAL_API FProbabilityGradeCell
{
	GENERATED_BODY()

	UPROPERTY() FText GradeName;
	UPROPERTY() FLinearColor GradeColor = FLinearColor::White;
	UPROPERTY() float Percent = 0.f;
	UPROPERTY() float BasePercent = -1.f;
	UPROPERTY() float NextPullPercent = -1.f;
};

USTRUCT()
struct COMPANYGROWTHRENEWAL_API FProbabilityItem
{
	GENERATED_BODY()

	UPROPERTY() FText Name;
	UPROPERTY() FText Tag;
	UPROPERTY() FText AmountText;
	UPROPERTY() float Percent = 0.f;
	UPROPERTY() TSoftObjectPtr<UTexture2D> Icon;
	// 비어 있지 않으면 잠금 행 ― % 자리에 이 글이 들어간다(「티어 3부터」)
	UPROPERTY() FText LockedText;
	// > 0 이면 「외 n종 · 각 n%」 요약 행
	UPROPERTY() int32 MoreCount = 0;
};

USTRUCT()
struct COMPANYGROWTHRENEWAL_API FProbabilityGroup
{
	GENERATED_BODY()

	UPROPERTY() FText GradeName;
	UPROPERTY() FLinearColor GradeColor = FLinearColor::White;
	UPROPERTY() float Percent = 0.f;
	UPROPERTY() int32 ItemCount = 0;
	UPROPERTY() TArray<FProbabilityItem> Items;
};

USTRUCT()
struct COMPANYGROWTHRENEWAL_API FProbabilityPity
{
	GENERATED_BODY()

	UPROPERTY() FText Label;
	UPROPERTY() int32 Current = 0;
	UPROPERTY() int32 Max = 0;
	UPROPERTY() FText RuleText;
};

USTRUCT()
struct COMPANYGROWTHRENEWAL_API FProbabilityMatrixRow
{
	GENERATED_BODY()

	UPROPERTY() FText GradeName;
	UPROPERTY() FLinearColor GradeColor = FLinearColor::White;
	// 음수 = 「상한」 칸
	UPROPERTY() TArray<float> Cells;
	// 있으면 셀 대신 모든 열을 합친 한 칸
	UPROPERTY() FText SpanText;
};

USTRUCT()
struct COMPANYGROWTHRENEWAL_API FProbabilityMatrix
{
	GENERATED_BODY()

	UPROPERTY() TArray<FText> ColumnTitles;
	UPROPERTY() TArray<FText> ColumnCaptions;
	UPROPERTY() TArray<FLinearColor> ColumnColors;
	UPROPERTY() TArray<FProbabilityMatrixRow> Rows;
	UPROPERTY() int32 CurrentRow = INDEX_NONE;
	UPROPERTY() int32 SelectedColumn = INDEX_NONE;
};

USTRUCT()
struct COMPANYGROWTHRENEWAL_API FProbabilityDecision
{
	GENERATED_BODY()

	UPROPERTY() FText Who;
	UPROPERTY() FText Sub;
	UPROPERTY() FText FromGrade;
	UPROPERTY() FLinearColor FromColor = FLinearColor::White;
	UPROPERTY() FText ToGrade;
	UPROPERTY() FLinearColor ToColor = FLinearColor::White;
	// 음수 = 결정 띠 숨김
	UPROPERTY() float Percent = -1.f;
	// true = 고른 명함 상한이 지금 등급 이하 ― ToGrade 가 「상한」이고 % 는 두지 않는다(표의 상한 칸과 같은 말)
	UPROPERTY() bool bAtCeiling = false;
};

USTRUCT()
struct COMPANYGROWTHRENEWAL_API FProbabilityInfoTab
{
	GENERATED_BODY()

	UPROPERTY() FText Label;
	UPROPERTY() FText SubLabel;
	UPROPERTY() FText BandText;
	UPROPERTY() TArray<FText> BandChips;
	UPROPERTY() TArray<FProbabilityGradeCell> Summary;
	UPROPERTY() TArray<FProbabilityGroup> Groups;
	// 출시 보상처럼 등급 띠 없이 한 줄씩 놓는 행
	UPROPERTY() TArray<FProbabilityItem> Rows;
	UPROPERTY() FText LockedHeader;
	UPROPERTY() TArray<FProbabilityItem> LockedRows;
	UPROPERTY() TArray<FProbabilityPity> Pity;
	UPROPERTY() FText NoteText;
};

USTRUCT()
struct COMPANYGROWTHRENEWAL_API FProbabilityInfoSpec
{
	GENERATED_BODY()

	UPROPERTY() FText Title;
	UPROPERTY() float PanelWidth = 1400.f;
	UPROPERTY() TArray<FProbabilityInfoTab> Tabs;
	UPROPERTY() int32 DefaultTab = 0;
	UPROPERTY() FText FootText;
	UPROPERTY() FProbabilityDecision Decision;
	UPROPERTY() FProbabilityMatrix Matrix;
};
