#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Entity/OverseasDiorama/OverseasDioramaStage.h"
#include "Manager/SoundManagerSubsystem.h"
#include "Misc/ScopeExit.h"
#include "Sound/SoundBase.h"
#include "Tests/OverseasDioramaTestSpecs.h"
#include "UObject/UnrealType.h"

// Unity 빌드에서 다른 시험 파일과 이름이 충돌하지 않도록 전용 네임스페이스를 쓴다.
namespace CGROverseasAudioTest
{
	static UWorld* FindPlayWorld()
	{
		if (!GEngine) { return nullptr; }
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if ((Context.WorldType == EWorldType::Game || Context.WorldType == EWorldType::PIE)
				&& Context.World() && Context.World()->GetGameInstance())
			{
			return Context.World();
			}
		}
		return nullptr;
	}

	static UAudioComponent* Voice(const AOverseasDioramaStage* Stage, const TCHAR* PropertyName)
	{
		const FObjectPropertyBase* Property = FindFProperty<FObjectPropertyBase>(
			AOverseasDioramaStage::StaticClass(), PropertyName);
		return Property ? Cast<UAudioComponent>(Property->GetObjectPropertyValue_InContainer(Stage)) : nullptr;
	}

	static bool CheckVoice(FAutomationTestBase& Test, UAudioComponent* Audio,
		const TCHAR* Label, const TCHAR* ExpectedPath)
	{
		if (!Test.TestNotNull(Label, Audio)) { return false; }
		if (!Test.TestTrue(FString::Printf(TEXT("%s is playing"), Label), Audio->IsPlaying())) { return false; }
		if (!Test.TestNotNull(FString::Printf(TEXT("%s has sound"), Label), Audio->GetSound())) { return false; }
		Test.TestEqual(FString::Printf(TEXT("%s uses its own SoundWave"), Label),
			Audio->GetSound()->GetPathName(), FString(ExpectedPath));
		Test.TestTrue(FString::Printf(TEXT("%s fades and auto destroys"), Label), !!Audio->bAutoDestroy);
		Test.TestFalse(FString::Printf(TEXT("%s is 2D"), Label), !!Audio->bAllowSpatialization);
		return true;
	}

	static bool CheckNoVoices(FAutomationTestBase& Test, const AOverseasDioramaStage* Stage, const TCHAR* Label)
	{
		bool bClear = true;
		for (const TCHAR* Name : { TEXT("MineDrillAudio"), TEXT("OilPumpAudio"), TEXT("FactoryWorkAudio") })
		{
			bClear &= Test.TestNull(FString::Printf(TEXT("%s: %s released"), Label, Name), Voice(Stage, Name));
		}
		return bClear;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGROverseasAudioLiveLifecycleTest,
	"CGR.Overseas.Audio.LiveLifecycle",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FCGROverseasAudioLiveLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace CGROverseasAudioTest;
	UWorld* PlayWorld = FindPlayWorld();
	if (!TestNotNull(TEXT("A Game/PIE world with a GameInstance is required"), PlayWorld)) { return false; }
	if (!TestTrue(TEXT("Audio playback must be enabled for this world"),
		GEngine->UseSound() && PlayWorld->bAllowAudioPlayback && PlayWorld->GetAudioDeviceRaw() != nullptr))
	{
		return false;
	}
	USoundManagerSubsystem* SoundManager = PlayWorld->GetGameInstance()->GetSubsystem<USoundManagerSubsystem>();
	if (!TestNotNull(TEXT("Live SoundManagerSubsystem is required"), SoundManager)) { return false; }

	const FGameAudioSettings OriginalSettings = SoundManager->GetAudioSettings();
	AOverseasDioramaStage* Stage = nullptr;
	ON_SCOPE_EXIT
	{
		if (IsValid(Stage))
		{
			Stage->StopLive();
			Stage->Destroy();
		}
		SoundManager->ApplyAudioSettings(OriginalSettings);
		SoundManager->SetMasterVolume(OriginalSettings.MasterVolume);
	};

	struct FSoundCase
	{
		FName Row;
		const TCHAR* Path;
	};
	const FSoundCase Drill{ TEXT("Diorama_MineDrill"),
		TEXT("/Game/CompanyGrowth/Audio/SFX/OverseasDiorama/SFX_Diorama_MineDrill.SFX_Diorama_MineDrill") };
	const FSoundCase Oil{ TEXT("Diorama_OilPump"),
		TEXT("/Game/CompanyGrowth/Audio/SFX/OverseasDiorama/SFX_Diorama_OilPump.SFX_Diorama_OilPump") };
	const FSoundCase Factory{ TEXT("Diorama_FactoryAssembly"),
		TEXT("/Game/CompanyGrowth/Audio/SFX/OverseasDiorama/SFX_Diorama_FactoryAssembly.SFX_Diorama_FactoryAssembly") };
	for (const FSoundCase& SoundCase : { Drill, Oil, Factory })
	{
		bool bFound = false;
		const FGameSFXTable Row = SoundManager->GetGameSFXData(SoundCase.Row, bFound);
		if (!TestTrue(FString::Printf(TEXT("GameSFX row %s is registered"), *SoundCase.Row.ToString()), bFound)
			|| !TestFalse(FString::Printf(TEXT("GameSFX row %s has a sound"), *SoundCase.Row.ToString()), Row.Sound.IsNull()))
		{
			return false;
		}
		if (!TestEqual(FString::Printf(TEXT("GameSFX row %s points to its facility sound"), *SoundCase.Row.ToString()),
			Row.Sound.ToSoftObjectPath().ToString(), FString(SoundCase.Path)))
		{
			return false;
		}
	}

	FGameAudioSettings ControlledSettings = OriginalSettings;
	ControlledSettings.MasterVolume = 1.f;
	ControlledSettings.SFXVolume = 1.f;
	ControlledSettings.bMuted = false;
	ControlledSettings.bSFXMuted = false;
	SoundManager->ApplyAudioSettings(ControlledSettings);

	Stage = PlayWorld->SpawnActor<AOverseasDioramaStage>(FVector(0.0, 0.0, 250000.0), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("Temporary live stage spawned"), Stage)) { return false; }
	UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(Stage);
	if (!TestNotNull(TEXT("Temporary capture target created"), Target)) { return false; }

	FOverseasDioramaSpec MineSpec = OverseasDioramaTestSpecs::BrazilMine();
	MineSpec.Mine.RateTier = 0;
	MineSpec.Mine.Units.Reset();
	for (int32 Line = 0; Line < 8; ++Line)
	{
		MineSpec.Mine.Units.Add(OverseasDioramaTestSpecs::Unit(EResourceType::Silicon,
			EDioramaSlotState::Running, 0.4f));
	}
	MineSpec.Mine.Units.Add(OverseasDioramaTestSpecs::Unit(EResourceType::Oil,
		EDioramaSlotState::Running, 0.4f));
	Stage->BuildFor(MineSpec, false);
	Stage->StartLive(Target);
	Stage->FocusModule(EDioramaModule::Mine, true);
	if (!TestTrue(TEXT("Stage entered live mode"), Stage->IsLive())) { return false; }
	UAudioComponent* DrillVoice = Voice(Stage, TEXT("MineDrillAudio"));
	UAudioComponent* OilVoice = Voice(Stage, TEXT("OilPumpAudio"));
	if (!CheckVoice(*this, DrillVoice, TEXT("Nine-line mine drill"), Drill.Path)
		|| !CheckVoice(*this, OilVoice, TEXT("Mixed mine oil pump"), Oil.Path))
	{
		return false;
	}
	TestNull(TEXT("Mine view has no factory voice"), Voice(Stage, TEXT("FactoryWorkAudio")));
	TestTrue(TEXT("Drill and pump use distinct audio components"), DrillVoice != OilVoice);
	TestTrue(TEXT("Audible drill has the approved 0.44 row and 0.5 stage mix"),
		FMath::IsNearlyEqual(DrillVoice->VolumeMultiplier, 0.22f, 0.001f));
	TestTrue(TEXT("Audible oil pump has the approved 0.55 row and 0.5 stage mix"),
		FMath::IsNearlyEqual(OilVoice->VolumeMultiplier, 0.275f, 0.001f));

	for (int32 Repeat = 0; Repeat < 3; ++Repeat)
	{
		Stage->FocusModule(EDioramaModule::Mine, true);
		Stage->SetProductionSpeedMultiplier(Repeat % 2 == 0 ? 2.f : 1.f);
		TestEqual(TEXT("Repeated focus and speed updates reuse the drill voice"),
			Voice(Stage, TEXT("MineDrillAudio")), DrillVoice);
		TestEqual(TEXT("Repeated focus and speed updates reuse the pump voice"),
			Voice(Stage, TEXT("OilPumpAudio")), OilVoice);
	}
	Stage->SetProductionSpeedMultiplier(2.f);
	TestTrue(TEXT("Hold boost raises the drill pitch only to 1.08"),
		FMath::IsNearlyEqual(DrillVoice->PitchMultiplier, 1.08f, 0.001f));

	SoundManager->SetMasterVolume(0.8f);
	SoundManager->SetCategoryVolume(ESoundCategory::SFX, 0.75f);
	TestEqual(TEXT("Volume changes keep the active drill voice"), Voice(Stage, TEXT("MineDrillAudio")), DrillVoice);
	TestTrue(TEXT("Master and SFX volume reach active drill"),
		FMath::IsNearlyEqual(DrillVoice->VolumeMultiplier, 0.132f, 0.001f));
	SoundManager->SetCategoryMuted(ESoundCategory::SFX, true);
	TestTrue(TEXT("SFX mute silences the existing voice"), FMath::IsNearlyZero(DrillVoice->VolumeMultiplier));
	TestTrue(TEXT("SFX mute also silences the oil voice"), FMath::IsNearlyZero(OilVoice->VolumeMultiplier));
	SoundManager->SetCategoryMuted(ESoundCategory::SFX, false);
	SoundManager->SetMuted(true);
	TestTrue(TEXT("Master mute silences the existing voice"), FMath::IsNearlyZero(DrillVoice->VolumeMultiplier));
	SoundManager->SetMuted(false);
	TestTrue(TEXT("Unmute restores the same drill voice"),
		Voice(Stage, TEXT("MineDrillAudio")) == DrillVoice && DrillVoice->VolumeMultiplier > 0.f);

	for (FDioramaMineUnit& Unit : MineSpec.Mine.Units)
	{
		Unit.State = EDioramaSlotState::Completed;
		Unit.Fill01 = 1.f;
	}
	Stage->BuildFor(MineSpec, false);
	CheckNoVoices(*this, Stage, TEXT("Completed/full mine"));

	MineSpec.Mine.Units[0].State = EDioramaSlotState::Empty;
	Stage->BuildFor(MineSpec, false);
	CheckNoVoices(*this, Stage, TEXT("Idle mine"));

	SoundManager->ApplyAudioSettings(ControlledSettings);
	Stage->BuildFor(OverseasDioramaTestSpecs::SaudiRefinery(), false);
	Stage->FocusModule(EDioramaModule::Mine, true);
	UAudioComponent* OilOnlyVoice = Voice(Stage, TEXT("OilPumpAudio"));
	if (!CheckVoice(*this, OilOnlyVoice, TEXT("Oil-only mine"), Oil.Path)) { return false; }
	TestTrue(TEXT("Oil-only mine uses the approved live mix"),
		FMath::IsNearlyEqual(OilOnlyVoice->VolumeMultiplier, 0.275f, 0.001f));
	TestNull(TEXT("Oil-only mine has no drill voice"), Voice(Stage, TEXT("MineDrillAudio")));

	Stage->BuildFor(OverseasDioramaTestSpecs::Korea4(), false);
	Stage->FocusModule(EDioramaModule::Factory, true);
	UAudioComponent* FactoryVoice = Voice(Stage, TEXT("FactoryWorkAudio"));
	if (!CheckVoice(*this, FactoryVoice, TEXT("Assembly factory"), Factory.Path)) { return false; }
	TestTrue(TEXT("Assembly factory uses the approved live mix"),
		FMath::IsNearlyEqual(FactoryVoice->VolumeMultiplier, 0.275f, 0.001f));
	TestNull(TEXT("Factory view has no mine voice"), Voice(Stage, TEXT("MineDrillAudio")));
	TestNull(TEXT("Factory view has no oil voice"), Voice(Stage, TEXT("OilPumpAudio")));

	Stage->StopLive();
	CheckNoVoices(*this, Stage, TEXT("StopLive"));
	Stage->StartLive(Target);
	if (!CheckVoice(*this, Voice(Stage, TEXT("FactoryWorkAudio")), TEXT("Reopened factory"), Factory.Path)) { return false; }
	const bool bDestroyed = Stage->Destroy();
	if (!TestTrue(TEXT("Temporary stage destroyed"), bDestroyed)) { return false; }
	CheckNoVoices(*this, Stage, TEXT("EndPlay"));
	Stage = nullptr;
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
