#include "Misc/AutomationTest.h"
#include "Utils/GachaRevealModel.h"

#if WITH_DEV_AUTOMATION_TESTS

// 익명 ns 금지 — 유니티 TU 병합 시 재정의 충돌
namespace GachaRevealModelTestUtil
{
	static TArray<FGachaRevealEntry> EntriesFromGrades(std::initializer_list<int32> Grades)
	{
		TArray<FGachaRevealEntry> Entries;
		for (const int32 Grade : Grades)
		{
			FGachaRevealEntry& E = Entries.AddDefaulted_GetRef();
			E.PullIndex = Entries.Num() - 1;
			E.Grade = Grade;
		}
		return Entries;
	}

	static FGachaRevealEntry EquipEntry(int32 PullIndex, int32 Grade, int32 SlotKey, int32 EquippedGrade, bool bEmployeeKnown)
	{
		FGachaRevealEntry E;
		E.PullIndex = PullIndex;
		E.Grade = Grade;
		E.SlotKey = SlotKey;
		E.bEmployeeKnown = bEmployeeKnown;
		E.EquippedGrade = EquippedGrade;
		return E;
	}

	static FString JoinIndices(const TArray<int32>& Values)
	{
		return FString::JoinBy(Values, TEXT(","), [](int32 V) { return FString::FromInt(V); });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaRevealModelTopTest,
	"CGR.Gacha.Reveal.Model.Top",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaRevealModelTopTest::RunTest(const FString& Parameters)
{
	using namespace GachaRevealModelTestUtil;
	TestEqual(TEXT("최고 SS 동률 = 먼저 뽑힌 2"), GachaRevealModel::FindTopIndex(EntriesFromGrades({0, 3, 4, 1, 4})), 2);
	TestEqual(TEXT("최고 A 이하 = 단독 장면 없음"), GachaRevealModel::FindTopIndex(EntriesFromGrades({0, 1, 2})), INDEX_NONE);
	TestEqual(TEXT("빈 결과"), GachaRevealModel::FindTopIndex(TArray<FGachaRevealEntry>()), INDEX_NONE);

	// 배열 순서가 아니라 PullIndex 가 「먼저」를 정한다
	TArray<FGachaRevealEntry> Swapped = EntriesFromGrades({5, 5});
	Swapped[0].PullIndex = 7;
	Swapped[1].PullIndex = 3;
	TestEqual(TEXT("동률은 PullIndex 작은 쪽"), GachaRevealModel::FindTopIndex(Swapped), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaRevealModelStampGroupsTest,
	"CGR.Gacha.Reveal.Model.StampGroups",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaRevealModelStampGroupsTest::RunTest(const FString& Parameters)
{
	using namespace GachaRevealModelTestUtil;
	const TArray<TPair<int32, TArray<int32>>> Groups = GachaRevealModel::BuildStampGroups(EntriesFromGrades({3, 5, 3, 4, 0, 4}), 1);
	if (!TestEqual(TEXT("묶음 수(Top 의 SSS 는 빠짐)"), Groups.Num(), 2)) { return false; }
	TestEqual(TEXT("첫 묶음 = S"), Groups[0].Key, 3);
	TestEqual(TEXT("S 묶음 카드"), JoinIndices(Groups[0].Value), FString(TEXT("0,2")));
	TestEqual(TEXT("둘째 묶음 = SS"), Groups[1].Key, 4);
	TestEqual(TEXT("SS 묶음 카드"), JoinIndices(Groups[1].Value), FString(TEXT("3,5")));
	TestEqual(TEXT("S 이상 없음 = 묶음 없음"), GachaRevealModel::BuildStampGroups(EntriesFromGrades({0, 2, 1}), INDEX_NONE).Num(), 0);

	// Top 과 같은 등급의 다른 카드는 도장으로 남는다
	const TArray<TPair<int32, TArray<int32>>> SameAsTop = GachaRevealModel::BuildStampGroups(EntriesFromGrades({4, 3, 4}), 0);
	if (!TestEqual(TEXT("Top 동급 묶음 수"), SameAsTop.Num(), 2)) { return false; }
	TestEqual(TEXT("Top 동급 S 묶음"), JoinIndices(SameAsTop[0].Value), FString(TEXT("1")));
	TestEqual(TEXT("Top 동급 SS 묶음 = Top 만 빠짐"), JoinIndices(SameAsTop[1].Value), FString(TEXT("2")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaRevealModelUpgradeTest,
	"CGR.Gacha.Reveal.Model.Upgrade",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaRevealModelUpgradeTest::RunTest(const FString& Parameters)
{
	using namespace GachaRevealModelTestUtil;
	TestEqual(TEXT("A → 승급 없음"), GachaRevealModel::UpgradeSteps(2).Num(), 0);
	TestEqual(TEXT("C → 승급 없음"), GachaRevealModel::UpgradeSteps(0).Num(), 0);
	TestEqual(TEXT("S → A,S"), JoinIndices(GachaRevealModel::UpgradeSteps(3)), FString(TEXT("2,3")));
	TestEqual(TEXT("SS → S,SS"), JoinIndices(GachaRevealModel::UpgradeSteps(4)), FString(TEXT("3,4")));
	TestEqual(TEXT("SSS → S,SS,SSS"), JoinIndices(GachaRevealModel::UpgradeSteps(5)), FString(TEXT("3,4,5")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaRevealModelSortTest,
	"CGR.Gacha.Reveal.Model.Sort",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaRevealModelSortTest::RunTest(const FString& Parameters)
{
	using namespace GachaRevealModelTestUtil;
	TArray<FGachaRevealEntry> Entries = EntriesFromGrades({1, 3, 3, 0});
	Entries[0].bNew = true;
	Entries[2].bNew = true;
	const TSet<int32> NoRecommended;
	TestEqual(TEXT("등급순: 등급 내림 → NEW 먼저"), JoinIndices(GachaRevealModel::SortedOrder(Entries, EGachaRevealSort::Grade, NoRecommended)), FString(TEXT("2,1,0,3")));
	TestEqual(TEXT("뽑은 순"), JoinIndices(GachaRevealModel::SortedOrder(Entries, EGachaRevealSort::PullOrder, NoRecommended)), FString(TEXT("0,1,2,3")));

	// 같은 등급·NEW 같음 → 추천 먼저, NEW 는 추천보다 앞
	TArray<FGachaRevealEntry> Ties = EntriesFromGrades({3, 3, 3});
	Ties[0].bNew = true;
	const TSet<int32> Recommended = {2};
	TestEqual(TEXT("NEW → 추천 → 뽑은 순"), JoinIndices(GachaRevealModel::SortedOrder(Ties, EGachaRevealSort::Grade, Recommended)), FString(TEXT("0,2,1")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaRevealModelRecommendPerSlotTest,
	"CGR.Gacha.Reveal.Model.Recommend.PerSlot",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaRevealModelRecommendPerSlotTest::RunTest(const FString& Parameters)
{
	using namespace GachaRevealModelTestUtil;
	constexpr int32 Head = 0;
	constexpr int32 Glasses = 1;
	constexpr int32 Hand = 3;
	const TArray<FGachaRevealEntry> Entries = {
		EquipEntry(0, 3, Head, 1, true),
		EquipEntry(1, 4, Head, 1, true),
		EquipEntry(2, 2, Glasses, 0, true),
		EquipEntry(3, 0, Hand, 0, true)};
	TestEqual(TEXT("머리 최고 SS 1개 + 안경 A, 손 C 는 장착 C 와 같아 제외"), JoinIndices(GachaRevealModel::PickRecommended(Entries)), FString(TEXT("1,2")));

	const TArray<FGachaRevealEntry> Tie = {EquipEntry(0, 4, Head, 1, true), EquipEntry(1, 4, Head, 1, true)};
	TestEqual(TEXT("부위 안 동률 = 먼저 뽑힌 것"), JoinIndices(GachaRevealModel::PickRecommended(Tie)), FString(TEXT("0")));

	const TArray<FGachaRevealEntry> NoSlot = {EquipEntry(0, 5, INDEX_NONE, 0, true)};
	TestEqual(TEXT("부위 없는 결과는 추천 없음"), GachaRevealModel::PickRecommended(NoSlot).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaRevealModelRecommendNoEmployeeTest,
	"CGR.Gacha.Reveal.Model.Recommend.NoEmployee",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaRevealModelRecommendNoEmployeeTest::RunTest(const FString& Parameters)
{
	using namespace GachaRevealModelTestUtil;
	// 직원을 알았다면 전부 추천됐을 결과(빈 부위·낮은 장착) ― 직원을 모르면 하나도 없어야 한다
	const TArray<FGachaRevealEntry> Entries = {
		EquipEntry(0, 5, 0, INDEX_NONE, false),
		EquipEntry(1, 4, 1, 0, false),
		EquipEntry(2, 3, 2, 1, false)};
	TestEqual(TEXT("직원 없이 연 화면 = 추천 0"), GachaRevealModel::PickRecommended(Entries).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaRevealModelRecommendEmptySlotTest,
	"CGR.Gacha.Reveal.Model.Recommend.EmptySlot",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaRevealModelRecommendEmptySlotTest::RunTest(const FString& Parameters)
{
	using namespace GachaRevealModelTestUtil;
	constexpr int32 Hand = 3;
	const TArray<FGachaRevealEntry> Entries = {EquipEntry(0, 0, Hand, INDEX_NONE, true)};
	TestEqual(TEXT("빈 부위에는 C 도 추천"), JoinIndices(GachaRevealModel::PickRecommended(Entries)), FString(TEXT("0")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaRevealModelSlotsTest,
	"CGR.Gacha.Reveal.Model.Slots",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaRevealModelSlotsTest::RunTest(const FString& Parameters)
{
	for (float CanvasW : {2264.f, 2304.f, 2559.f, 2560.f, 3120.f})
	{
		for (int32 Count : {1, 10, 30})
		{
			const TArray<FGachaRevealRect> Dealt = GachaRevealModel::ComputeSlots(Count, CanvasW, false);
			const TArray<FGachaRevealRect> Settled = GachaRevealModel::ComputeSlots(Count, CanvasW, true);
			if (!TestEqual(TEXT("공개 카드 수"), Dealt.Num(), Count)
				|| !TestEqual(TEXT("결과 카드 수"), Settled.Num(), Count)) { continue; }
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const FGachaRevealRect& Rect = Settled[Index];
				TestTrue(TEXT("정리하며 카드 크기가 줄지 않음"), FMath::IsNearlyEqual(Dealt[Index].W, Rect.W));
				TestTrue(TEXT("카드가 화면 여백과 결과 영역 안에 위치"), Rect.X >= 100.f && Rect.X + Rect.W <= CanvasW - 100.f
					&& Rect.Y >= 270.f && Rect.Y + Rect.H <= 1258.f && Rect.W > 0.f && Rect.W == Rect.H);
				for (int32 Other = Index + 1; Other < Count; ++Other)
				{
					const FGachaRevealRect& Next = Settled[Other];
					TestTrue(TEXT("결과 카드끼리 겹치지 않음"), Rect.X + Rect.W <= Next.X || Next.X + Next.W <= Rect.X
						|| Rect.Y + Rect.H <= Next.Y || Next.Y + Next.H <= Rect.Y);
				}
			}
			if (Count == 1)
			{
				TestEqual(TEXT("단건 카드 360"), Settled[0].W, 360.f);
				TestEqual(TEXT("단건 중심 높이"), Settled[0].Y + Settled[0].H * 0.5f, 560.f);
				TestEqual(TEXT("단건 정보판 앞 여백"), Settled[0].X + Settled[0].W, CanvasW * 0.5f - 140.f);
			}
		}
	}
	TestTrue(TEXT("넓은 화면은 10회 기존 상한보다 크게 표시"), GachaRevealModel::ComputeSlots(10, 3120.f, true)[0].W > 290.f);
	TestTrue(TEXT("넓은 화면은 30회 기존 상한보다 크게 표시"), GachaRevealModel::ComputeSlots(30, 3120.f, true)[0].W > 224.f);
	TestEqual(TEXT("0장 = 빈 배열"), GachaRevealModel::ComputeSlots(0, 2560.f, false).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaRevealModelSlotsPartialTest,
	"CGR.Gacha.Reveal.Model.SlotsPartial",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaRevealModelSlotsPartialTest::RunTest(const FString& Parameters)
{
	for (float CanvasW : {2304.f, 2560.f, 3120.f})
	{
		for (int32 Count = 2; Count < 30; ++Count)
		{
			for (bool bSettled : {false, true})
			{
				const TArray<FGachaRevealRect> Rects = GachaRevealModel::ComputeSlots(Count, CanvasW, bSettled);
				if (!TestEqual(TEXT("부분 지급 카드 수"), Rects.Num(), Count)) { continue; }
				const int32 Columns = Count <= 10 ? 5 : 8;
				const int32 LastRowStart = ((Count - 1) / Columns) * Columns;
				const int32 FirstRowEnd = FMath::Min(Columns, Count) - 1;
				const float FirstCenter = (Rects[0].X + Rects[FirstRowEnd].X + Rects[FirstRowEnd].W) * 0.5f;
				const float LastCenter = (Rects[LastRowStart].X + Rects.Last().X + Rects.Last().W) * 0.5f;
				TestEqual(TEXT("마지막 부분 행도 같은 중심에 정렬"), LastCenter, FirstCenter, 0.01f);
				for (const FGachaRevealRect& Rect : Rects)
				{
					TestTrue(TEXT("부분 지급 카드도 결과 영역 안에 위치"), Rect.X >= 100.f && Rect.X + Rect.W <= CanvasW - 100.f
						&& Rect.Y >= 270.f && Rect.Y + Rect.H <= 1258.f);
				}
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGRGachaRevealModelTallyTest,
	"CGR.Gacha.Reveal.Model.Tally",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FCGRGachaRevealModelTallyTest::RunTest(const FString& Parameters)
{
	using namespace GachaRevealModelTestUtil;
	TestEqual(TEXT("고급 장비 가중치 + 결과 {A,S}"), JoinIndices(GachaRevealModel::TallyGrades({0, 0, 5500, 3500, 800, 200}, EntriesFromGrades({2, 3, 3}))), FString(TEXT("5,4,3,2")));
	TestEqual(TEXT("결과에 없어도 가중치>0 이면 표시"), JoinIndices(GachaRevealModel::TallyGrades({45, 30, 18, 6, 1, 0}, EntriesFromGrades({1, 2}))), FString(TEXT("4,3,2,1,0")));
	TestEqual(TEXT("가중치 0 이어도 나온 등급은 표시"), JoinIndices(GachaRevealModel::TallyGrades({0, 30, 50, 17, 3, 0}, EntriesFromGrades({0, 2}))), FString(TEXT("4,3,2,1,0")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
