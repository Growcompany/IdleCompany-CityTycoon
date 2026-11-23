#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Data/ManufacturingResearchRules.h"
#include "Data/GameSaveData.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FManufacturingResearchWorkTest,
    "CGR.Manufacturing.Research.WorkAndCapability", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FManufacturingResearchWorkTest::RunTest(const FString& Parameters)
{
    using namespace ManufacturingResearchRules;
    FManufacturingResearchState Research;
    Research.ProjectIndex = 1;
    const TArray<int32> Required = {5, 4, 3};
    const TArray<double> Targets = {10., 8., 6.};
    TestTrue(TEXT("Surplus in other fields cannot cover a capability shortage"),
        Advance(Research, {100, 100, 2}, Required, Targets, 10., 4.) == EManufacturingResearchStep::Paused);
    TestEqual(TEXT("Paused development keeps no time"), Research.ElapsedSeconds, 0.);
    TestTrue(TEXT("Qualified team runs the timer"),
        Advance(Research, Required, Required, Targets, 10., 4.) == EManufacturingResearchStep::Running);
    TestEqual(TEXT("Time passes at the real rate"), Research.ElapsedSeconds, 4.);
    TestTrue(TEXT("Removing required staff pauses the timer"),
        Advance(Research, {0, 0, 0}, Required, Targets, 10., 4.) == EManufacturingResearchStep::Paused);
    TestEqual(TEXT("Paused development retains elapsed time"), Research.ElapsedSeconds, 4.);
    Research.Scores = {10., 8., 5.};
    TestTrue(TEXT("One short field fails when time runs out"),
        Advance(Research, Required, Required, Targets, 10., 6.) == EManufacturingResearchStep::Failed);
    TestEqual(TEXT("Timer caps at the authored duration"), Research.ElapsedSeconds, 10.);
    FManufacturingResearchState Passing;
    Passing.ProjectIndex = 2;
    Passing.Scores = {12., 8., 6.};
    TestTrue(TEXT("Every field at target succeeds when time runs out"),
        Advance(Passing, Required, Required, Targets, 10., 10.) == EManufacturingResearchStep::Succeeded);
    const TArray<double> Computed = ComputeTargets({4, 3, 3}, 18, 22, 19);
    TestTrue(TEXT("Largest weight takes the project minimum line"), FMath::IsNearlyEqual(Computed[0], 59. / 3., 1.e-3));
    TestTrue(TEXT("Other fields scale by weight"), FMath::IsNearlyEqual(Computed[1], 59. / 3. * .75, 1.e-3));
    TestTrue(TEXT("Zero weight needs no score"), FMath::IsNearlyZero(ComputeTargets({4, 0, 3}, 18, 22, 19)[1]));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FManufacturingResearchSaveTest,
    "CGR.Manufacturing.Research.RestartAndUnlock", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FManufacturingResearchSaveTest::RunTest(const FString& Parameters)
{
    TStrongObjectPtr<USaveGame_GameData> Save(NewObject<USaveGame_GameData>());
    auto& Office = Save->GameData.OfficeDataMap.FindOrAdd(7);
    Office.ManufacturingResearch.ProjectIndex = 1;
    Office.ManufacturingResearch.ElapsedSeconds = 4.75;
    Office.ManufacturingResearch.Scores = {3., 2., 1.};
    Office.PendingManufacturingResearchFailure.ProjectIndex = 2;
    Office.PendingManufacturingResearchFailure.Scores = {5., 4., 0.5};
    TArray<uint8> Bytes;
    if (!TestTrue(TEXT("Save partial research"), UGameplayStatics::SaveGameToMemory(Save.Get(), Bytes))) return false;
    TStrongObjectPtr<USaveGame_GameData> Loaded(Cast<USaveGame_GameData>(UGameplayStatics::LoadGameFromMemory(Bytes)));
    if (!TestNotNull(TEXT("Reload partial research"), Loaded.Get())) return false;
    auto& Restored = Loaded->GameData.OfficeDataMap.FindChecked(7);
    TestEqual(TEXT("Active product survives restart"), Restored.ManufacturingResearch.ProjectIndex, 1);
    TestEqual(TEXT("Elapsed time survives restart"), Restored.ManufacturingResearch.ElapsedSeconds, 4.75);
    TestEqual(TEXT("Field scores survive restart"), Restored.ManufacturingResearch.Scores[1], 2.);
    TestEqual(TEXT("Failed result survives restart"), Restored.PendingManufacturingResearchFailure.ProjectIndex, 2);
    TestEqual(TEXT("Failed scores survive restart"), Restored.PendingManufacturingResearchFailure.Scores[2], .5);
    TestTrue(TEXT("Only the remaining time is needed after restart"), ManufacturingResearchRules::Advance(
        Restored.ManufacturingResearch, {5, 4, 3}, {5, 4, 3}, {1., 1., 1.}, 10., 5.25) == EManufacturingResearchStep::Succeeded);
    Restored.TierProgress.RecordProjectClear(1);
    Restored.TierProgress.RecordProjectClear(1);
    TestEqual(TEXT("Same product cannot count twice toward tier unlock"), Restored.TierProgress.ClearedProjects.Num(), 1);
    Restored.PendingManufacturingResearchResults.AddUnique(1);
    TArray<uint8> CompletedBytes;
    if (!TestTrue(TEXT("Save completed research result"), UGameplayStatics::SaveGameToMemory(Loaded.Get(), CompletedBytes))) return false;
    TStrongObjectPtr<USaveGame_GameData> Completed(Cast<USaveGame_GameData>(UGameplayStatics::LoadGameFromMemory(CompletedBytes)));
    if (!TestNotNull(TEXT("Reload completed research result"), Completed.Get())) return false;
    auto& CompletedOffice = Completed->GameData.OfficeDataMap.FindChecked(7);
    TestEqual(TEXT("Pending result survives restart"), CompletedOffice.PendingManufacturingResearchResults.Num(), 1);
    TestEqual(TEXT("Pending result identifies the product"), CompletedOffice.PendingManufacturingResearchResults[0], 1);
    CompletedOffice.PendingManufacturingResearchResults.RemoveSingle(1);
    TestTrue(TEXT("Stored pending result can be removed"), CompletedOffice.PendingManufacturingResearchResults.IsEmpty());
    const int32 RequiredClears = FTierLayout::ClearToUnlock(1);
    for (int32 Project = 2; Project <= RequiredClears; ++Project) Restored.TierProgress.RecordProjectClear(Project);
    TestEqual(TEXT("Distinct completed products unlock the next tier"), Restored.TierProgress.CurrentTier, 2);
    return true;
}
#endif
