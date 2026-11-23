#pragma once

#include "CoreMinimal.h"
#include "UI/Panel/ProbabilityInfo/ProbabilityInfoTypes.h"
#include "Engine/Texture2D.h"

// 공용 확률 창 시험·캡처용 스펙. 값은 시안 template.html 의 REC / EQ / 잠재 표 / LOOT 데이터 그대로라
// 캡처를 시안과 수치 대조(Tools/MockupParity/probability_info)할 수 있다. 장비는 스트레스(233종 전부 + 긴 이름)로 키웠다.
namespace ProbabilityInfoFixtures
{
	inline const TCHAR* LongItemName()
	{
		return TEXT("아주아주긴이름의 무지개 뿔 장식 투구 스페셜 에디션");
	}

	inline FLinearColor Hex(uint8 R, uint8 G, uint8 B)
	{
		return FLinearColor(FColor(R, G, B));
	}

	inline FText T(const TCHAR* Text)
	{
		return FText::FromString(Text);
	}

	inline FProbabilityGradeCell Cell(const TCHAR* Grade, FLinearColor Color, float Percent, float Base = -1.f)
	{
		FProbabilityGradeCell Out;
		Out.GradeName = T(Grade);
		Out.GradeColor = Color;
		Out.Percent = Percent;
		Out.BasePercent = Base;
		return Out;
	}

	inline FProbabilityPity Pity(const TCHAR* Label, int32 Current, int32 Max, const TCHAR* Rule)
	{
		FProbabilityPity Out;
		Out.Label = T(Label);
		Out.Current = Current;
		Out.Max = Max;
		Out.RuleText = T(Rule);
		return Out;
	}

	// 채용 등급색(시안 GR)
	inline FLinearColor Common() { return Hex(0xA6, 0xA6, 0xA6); }
	inline FLinearColor Unusual() { return Hex(0x4C, 0xD9, 0x64); }
	inline FLinearColor Rare() { return Hex(0x34, 0xAA, 0xDC); }
	inline FLinearColor Epic() { return Hex(0xAF, 0x52, 0xDE); }
	inline FLinearColor Legend() { return Hex(0xFF, 0xCC, 0x00); }

	inline TArray<FProbabilityGradeCell> RecruitSummary(float C, float U, float R, float E, float L)
	{
		return { Cell(TEXT("일반"), Common(), C), Cell(TEXT("고급"), Unusual(), U), Cell(TEXT("레어"), Rare(), R),
			Cell(TEXT("에픽"), Epic(), E), Cell(TEXT("레전드"), Legend(), L) };
	}

	/** 채용형: 탭 3 · 요약 5칸(레전드 0%) · 첫 탭 = 띠 + 기본값 표기 + 안내, 둘째·셋째 = 보장 1줄. */
	inline FProbabilityInfoSpec MakeRecruitSpec()
	{
		FProbabilityInfoSpec Spec;
		Spec.Title = T(TEXT("채용 확률 정보"));
		Spec.PanelWidth = 1400.f;
		Spec.FootText = T(TEXT("확률은 반올림해 표시합니다 · 진행도 막대 값은 예시"));

		FProbabilityInfoTab Normal;
		Normal.Label = T(TEXT("일반 채용권"));
		Normal.BandText = T(TEXT("HR 31 적용 중"));
		Normal.BandChips = { T(TEXT("직원 30")), T(TEXT("건물 특성 +1")) };
		Normal.Summary = { Cell(TEXT("일반"), Common(), 62.6f, 63.f), Cell(TEXT("고급"), Unusual(), 25.25f, 25.f),
			Cell(TEXT("레어"), Rare(), 11.1f, 11.f), Cell(TEXT("에픽"), Epic(), 1.05f, 1.f), Cell(TEXT("레전드"), Legend(), 0.f) };
		Normal.NoteText = T(TEXT("일반 채용권은 보장이 없습니다. 레전드 직원은 고급·프리미엄 채용권에서만 나옵니다."));

		const TCHAR* LegendRule = TEXT("40회부터 회당 레전드 +2%p · 60회째 레전드 확정");
		FProbabilityInfoTab Advanced;
		Advanced.Label = T(TEXT("고급 채용권"));
		Advanced.BandText = T(TEXT("HR은 일반 채용권에만 적용됩니다"));
		Advanced.Summary = RecruitSummary(10.f, 40.f, 35.f, 13.f, 2.f);
		Advanced.Pity = { Pity(TEXT("레전드 보장"), 12, 60, LegendRule) };

		FProbabilityInfoTab Premium;
		Premium.Label = T(TEXT("프리미엄 채용권"));
		Premium.BandText = T(TEXT("HR은 일반 채용권에만 적용됩니다"));
		Premium.Summary = RecruitSummary(0.f, 15.f, 40.f, 30.f, 15.f);
		Premium.Pity = { Pity(TEXT("레전드 보장"), 3, 60, LegendRule) };

		Spec.Tabs = { Normal, Advanced, Premium };
		return Spec;
	}

	struct FNamedItem
	{
		const TCHAR* Name;
		const TCHAR* Tag;
	};

	struct FEquipGrade
	{
		const TCHAR* Grade;
		uint8 R, G, B;
		int32 Count;
		TArray<FNamedItem> Named;
	};

	inline const TArray<FEquipGrade>& EquipGrades()
	{
		// 높은 등급부터(목록 순서). 이름 = 시안 EQI, 나머지는 번호로 채워 233종(시안 EQN 합)을 전부 펼친다
		static const TArray<FEquipGrade> Grades = {
			{ TEXT("SSS"), 0xFF, 0x57, 0x3D, 5, { { LongItemName(), TEXT("머리") }, { TEXT("상어 모자"), TEXT("머리") },
				{ TEXT("파라오 모자"), TEXT("머리") }, { TEXT("천사 날개"), TEXT("등") }, { TEXT("고리 장치 백팩"), TEXT("등") } } },
			{ TEXT("SS"), 0xFF, 0xAD, 0x24, 14, { { TEXT("리본 머리띠"), TEXT("머리") }, { TEXT("무지개 뿔 모자"), TEXT("머리") },
				{ TEXT("고리 장식 모자"), TEXT("머리") }, { TEXT("깃 장식 투구"), TEXT("머리") }, { TEXT("바이킹 투구"), TEXT("머리") },
				{ TEXT("뾰족 모자"), TEXT("머리") }, { TEXT("뿔 투구"), TEXT("머리") }, { TEXT("나비 날개"), TEXT("등") },
				{ TEXT("파란 나비 날개"), TEXT("등") }, { TEXT("기계 장치 백팩"), TEXT("등") }, { TEXT("거북 등껍질"), TEXT("등") },
				{ TEXT("검 등짐"), TEXT("등") }, { TEXT("박쥐 날개"), TEXT("등") }, { TEXT("파란 글라이더"), TEXT("등") } } },
			{ TEXT("S"), 0xA3, 0x4F, 0xE6, 28, { { TEXT("슬림 바이저"), TEXT("안경") }, { TEXT("안테나 모자"), TEXT("머리") },
				{ TEXT("마법사 모자"), TEXT("머리") }, { TEXT("로봇 헬멧"), TEXT("머리") }, { TEXT("공룡 모자"), TEXT("머리") },
				{ TEXT("동물 모자"), TEXT("머리") }, { TEXT("안경 머리띠"), TEXT("머리") }, { TEXT("고리 머리띠"), TEXT("머리") },
				{ TEXT("광대 모자"), TEXT("머리") }, { TEXT("꽃 머리띠"), TEXT("머리") }, { TEXT("마시멜로 모자"), TEXT("머리") } } },
			{ TEXT("A"), 0x3F, 0x86, 0xEC, 43, { { TEXT("별모양 안경"), TEXT("안경") }, { TEXT("스포츠 선글라스"), TEXT("안경") },
				{ TEXT("신발"), TEXT("신발") }, { TEXT("메신저백"), TEXT("등") } } },
			{ TEXT("B"), 0x3D, 0xAD, 0x61, 58, { { TEXT("베레모"), TEXT("머리") }, { TEXT("페도라"), TEXT("머리") } } },
			{ TEXT("C"), 0xA6, 0xAD, 0xB8, 85, { { TEXT("캡"), TEXT("머리") }, { TEXT("비니"), TEXT("머리") } } },
		};
		return Grades;
	}

	// Weights = 요약 칸 순서(C, B, A, S, SS, SSS)
	inline FProbabilityInfoTab EquipTab(const TCHAR* Label, const float (&Weights)[6], TArray<FProbabilityPity> PityRows)
	{
		FProbabilityInfoTab Tab;
		Tab.Label = T(Label);
		const TArray<FEquipGrade>& Grades = EquipGrades();
		for (int32 SummaryIndex = 0; SummaryIndex < 6; ++SummaryIndex)
		{
			const FEquipGrade& Grade = Grades[5 - SummaryIndex];
			Tab.Summary.Add(Cell(Grade.Grade, Hex(Grade.R, Grade.G, Grade.B), Weights[SummaryIndex]));
		}
		for (int32 GradeIndex = 0; GradeIndex < Grades.Num(); ++GradeIndex)
		{
			const FEquipGrade& Grade = Grades[GradeIndex];
			const float Percent = Weights[5 - GradeIndex];
			if (!(Percent > 0.f))
			{
				continue;
			}
			FProbabilityGroup Group;
			Group.GradeName = T(Grade.Grade);
			Group.GradeColor = Hex(Grade.R, Grade.G, Grade.B);
			Group.Percent = Percent;
			Group.ItemCount = Grade.Count;
			for (int32 ItemIndex = 0; ItemIndex < Grade.Count; ++ItemIndex)
			{
				FProbabilityItem Item;
				if (Grade.Named.IsValidIndex(ItemIndex))
				{
					Item.Name = T(Grade.Named[ItemIndex].Name);
					Item.Tag = T(Grade.Named[ItemIndex].Tag);
				}
				else
				{
					Item.Name = FText::FromString(FString::Printf(TEXT("%s 장비 %d"), Grade.Grade, ItemIndex + 1));
					Item.Tag = T(TEXT("손"));
				}
				Item.Percent = Percent / static_cast<float>(Grade.Count);
				Group.Items.Add(Item);
			}
			Tab.Groups.Add(Group);
		}
		Tab.Pity = MoveTemp(PityRows);
		return Tab;
	}

	/** 장비형 스트레스: 탭 3 · 요약 6칸 · 첫 탭 품목 233개(첫 칸 = 긴 이름) · 보장 3줄. */
	inline FProbabilityInfoSpec MakeEquipmentStressSpec()
	{
		FProbabilityInfoSpec Spec;
		Spec.Title = T(TEXT("장비 뽑기 확률 정보"));
		Spec.PanelWidth = 1400.f;
		Spec.FootText = T(TEXT("같은 등급 안의 품목은 모두 같은 확률입니다 · 확률은 반올림해 표시합니다"));
		const float NormalWeights[6] = { 45.f, 30.f, 18.f, 5.f, 1.5f, 0.5f };
		const float AdvancedWeights[6] = { 0.f, 0.f, 55.f, 35.f, 8.f, 2.f };
		const float BestWeights[6] = { 0.f, 0.f, 0.f, 70.f, 25.f, 5.f };
		Spec.Tabs = {
			EquipTab(TEXT("일반 장비 상자"), NormalWeights, { Pity(TEXT("S 이상 보장"), 0, 10, TEXT("10회 안에 S 이상 1개")),
				Pity(TEXT("SS 이상 보장"), 0, 80, TEXT("80회 안에 SS 이상 1개")), Pity(TEXT("SSS 보장"), 0, 200, TEXT("200회째 SSS 확정")) }),
			EquipTab(TEXT("고급 장비 상자"), AdvancedWeights, { Pity(TEXT("S 이상 보장"), 0, 5, TEXT("5회 안에 S 이상 1개")),
				Pity(TEXT("SS 이상 보장"), 0, 30, TEXT("30회 안에 SS 이상 1개")), Pity(TEXT("SSS 보장"), 0, 100, TEXT("100회째 SSS 확정")) }),
			EquipTab(TEXT("최고급 장비 상자"), BestWeights, { Pity(TEXT("SS 이상 보장"), 0, 10, TEXT("10회 안에 SS 이상 1개")),
				Pity(TEXT("SSS 보장"), 0, 40, TEXT("40회째 SSS 확정")) }),
		};
		return Spec;
	}

	/** 잠재형: 탭 없음 · 결정 띠 · 현재 등급 × 명함 표(상한 칸 · 합친 칸 · 지금 줄 · 고른 열). */
	inline FProbabilityInfoSpec MakePotentialSpec()
	{
		FProbabilityInfoSpec Spec;
		Spec.Title = T(TEXT("명함 등급 상승 확률"));
		Spec.PanelWidth = 1120.f;
		Spec.FootText = T(TEXT("한 번에 한 등급만 오릅니다 · 상한에 닿은 명함은 등급은 그대로 두고 옵션 값만 다시 정합니다"));

		Spec.Decision.Who = T(TEXT("최목묵"));
		Spec.Decision.Sub = T(TEXT("잠재능력 · 종이 명함 사용"));
		Spec.Decision.FromGrade = T(TEXT("일반"));
		Spec.Decision.FromColor = Common();
		Spec.Decision.ToGrade = T(TEXT("고급"));
		Spec.Decision.ToColor = Unusual();
		Spec.Decision.Percent = 30.f;

		FProbabilityMatrix& Matrix = Spec.Matrix;
		Matrix.ColumnTitles = { T(TEXT("종이 명함")), T(TEXT("골드 명함")), T(TEXT("블랙 명함")) };
		Matrix.ColumnCaptions = { T(TEXT("레어까지")), T(TEXT("에픽까지")), T(TEXT("레전드까지")) };
		Matrix.ColumnColors = { Rare(), Epic(), Legend() };
		auto Row = [](const TCHAR* Grade, FLinearColor Color, TArray<float> Cells, const TCHAR* Span = nullptr)
		{
			FProbabilityMatrixRow Out;
			Out.GradeName = T(Grade);
			Out.GradeColor = Color;
			Out.Cells = MoveTemp(Cells);
			if (Span)
			{
				Out.SpanText = T(Span);
			}
			return Out;
		};
		Matrix.Rows = { Row(TEXT("일반"), Common(), { 30.f, 30.f, 30.f }), Row(TEXT("고급"), Unusual(), { 10.f, 10.f, 10.f }),
			Row(TEXT("레어"), Rare(), { -1.f, 2.5f, 2.5f }), Row(TEXT("에픽"), Epic(), { -1.f, -1.f, 0.5f }),
			Row(TEXT("레전드"), Legend(), {}, TEXT("최고 등급 · 더 오르지 않습니다")) };
		Matrix.CurrentRow = 0;
		Matrix.SelectedColumn = 0;
		return Spec;
	}

	inline FProbabilityItem Reward(const TCHAR* IconPath, const TCHAR* Name, const TCHAR* Amount, float Percent, const TCHAR* Locked = nullptr)
	{
		FProbabilityItem Out;
		Out.Icon = TSoftObjectPtr<UTexture2D>(FSoftObjectPath(IconPath));
		Out.Name = T(Name);
		if (Amount)
		{
			Out.AmountText = T(Amount);
		}
		Out.Percent = Percent;
		if (Locked)
		{
			Out.LockedText = T(Locked);
		}
		return Out;
	}

	/** 출시 보상형: 탭 3(둘째 줄 있음) · 기본 = 대박 탭 · 보상 줄 3 + 잠금 머리 + 잠금 줄 4. */
	inline FProbabilityInfoSpec MakeLaunchSpec()
	{
		const TCHAR* RecruitN = TEXT("/Game/CompanyGrowth/UI/Textures/UIIcon/RecruitTicketNormal.RecruitTicketNormal");
		const TCHAR* RecruitA = TEXT("/Game/CompanyGrowth/UI/Textures/UIIcon/RecruitTicketAdvanced.RecruitTicketAdvanced");
		const TCHAR* RecruitP = TEXT("/Game/CompanyGrowth/UI/Textures/UIIcon/RecruitTicketPremium.RecruitTicketPremium");
		const TCHAR* TraitN = TEXT("/Game/CompanyGrowth/UI/Textures/UIIcon/BuildingTraitTicketNormal.BuildingTraitTicketNormal");
		const TCHAR* TraitA = TEXT("/Game/CompanyGrowth/UI/Textures/UIIcon/BuildingTraitTicketAdvanced.BuildingTraitTicketAdvanced");
		const TCHAR* SkinN = TEXT("/Game/CompanyGrowth/UI/Textures/UIIcon/SkinTicketNormal.SkinTicketNormal");
		const TCHAR* SkinA = TEXT("/Game/CompanyGrowth/UI/Textures/UIIcon/SkinTicketAdvanced.SkinTicketAdvanced");
		const TCHAR* Band = TEXT("출시 보상 칸마다 따로 뽑습니다 · 티어 1 기준 · 합계 100%");

		FProbabilityInfoSpec Spec;
		Spec.Title = T(TEXT("출시 보상 확률"));
		Spec.PanelWidth = 1300.f;
		Spec.DefaultTab = 2;

		FProbabilityInfoTab Fair;
		Fair.Label = T(TEXT("무난"));
		Fair.SubLabel = T(TEXT("23점 이하"));
		Fair.BandText = T(Band);
		Fair.Rows = { Reward(RecruitN, TEXT("일반 채용권"), TEXT("1장"), 57.14f), Reward(SkinN, TEXT("일반 스킨 뽑기권"), TEXT("1장"), 42.86f) };

		FProbabilityInfoTab Good;
		Good.Label = T(TEXT("호평"));
		Good.SubLabel = T(TEXT("24~31점"));
		Good.BandText = T(Band);
		Good.Rows = { Reward(RecruitN, TEXT("일반 채용권"), TEXT("1장"), 53.33f), Reward(SkinN, TEXT("일반 스킨 뽑기권"), TEXT("1장"), 26.67f),
			Reward(RecruitA, TEXT("고급 채용권"), TEXT("1장"), 20.f) };

		FProbabilityInfoTab Hit;
		Hit.Label = T(TEXT("대박"));
		Hit.SubLabel = T(TEXT("32점 이상"));
		Hit.BandText = T(Band);
		Hit.Rows = { Reward(TraitN, TEXT("일반 특성 뽑기권"), TEXT("1장"), 60.98f), Reward(RecruitN, TEXT("일반 채용권"), TEXT("1장"), 31.71f),
			Reward(RecruitN, TEXT("일반 채용권"), TEXT("2장"), 7.32f) };
		Hit.LockedHeader = T(TEXT("높은 티어에서 열리는 보상"));
		Hit.LockedRows = { Reward(RecruitA, TEXT("고급 채용권"), nullptr, 0.f, TEXT("티어 3부터")),
			Reward(TraitA, TEXT("고급 특성 뽑기권"), nullptr, 0.f, TEXT("티어 5부터")),
			Reward(SkinA, TEXT("고급 스킨 뽑기권"), nullptr, 0.f, TEXT("티어 5부터")),
			Reward(RecruitP, TEXT("프리미엄 채용권"), nullptr, 0.f, TEXT("티어 7부터")) };

		Spec.Tabs = { Fair, Good, Hit };
		return Spec;
	}

	struct FFixture
	{
		// 대조 그룹 이름(Tools/MockupParity/probability_info/pairs.json)
		FString Key;
		FProbabilityInfoSpec Spec;
	};

	inline TArray<FFixture> AllFixtures()
	{
		TArray<FFixture> Out;
		Out.Add({ TEXT("rec"), MakeRecruitSpec() });
		Out.Add({ TEXT("eq"), MakeEquipmentStressSpec() });
		Out.Add({ TEXT("pot"), MakePotentialSpec() });
		Out.Add({ TEXT("loot"), MakeLaunchSpec() });
		return Out;
	}

	inline int32 GroupCount(const FProbabilityInfoSpec& Spec, int32 TabIndex)
	{
		return Spec.Tabs.IsValidIndex(TabIndex) ? Spec.Tabs[TabIndex].Groups.Num() : 0;
	}
}
