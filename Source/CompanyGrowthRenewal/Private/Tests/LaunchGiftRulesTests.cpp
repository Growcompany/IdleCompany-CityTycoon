#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Data/LaunchGiftRules.h"
#include "Data/MailboxRules.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLaunchGiftRulesTest, "CGR.LiveOps.LaunchGiftRules",
	EAutomationTestFlags::ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FLaunchGiftRulesTest::RunTest(const FString& Parameters)
{
	TestFalse(TEXT("forced tutorial cannot receive the gift"), FLaunchGiftRules::CanDeliver(false, false));
	TestFalse(TEXT("prepared completion before successful save cannot receive"), FLaunchGiftRules::CanDeliver(false, true));
	TestFalse(TEXT("dev tutorial replay of a completed save cannot receive"), FLaunchGiftRules::CanDeliver(true, false));
	TestTrue(TEXT("successful clear and already completed save can receive"), FLaunchGiftRules::CanDeliver(true, true));

	FMailboxSaveData MailboxSave;
	FMailEntry Launch;
	Launch.Id = FGuid::NewGuid();
	Launch.SourceKey = TEXT("GM_Launch");
	Launch.ExpireUnix = 2000;
	TestTrue(TEXT("unconsumed launch source can arrive"), FMailboxRules::CanReceiveGlobal(MailboxSave, Launch.SourceKey));
	FMailboxRules::Push(MailboxSave, Launch);
	TestFalse(TEXT("repeat refresh cannot redeliver"), FMailboxRules::CanReceiveGlobal(MailboxSave, Launch.SourceKey));
	FMailboxSaveData Reloaded = MailboxSave;
	TestFalse(TEXT("source remains consumed after save reload"), FMailboxRules::CanReceiveGlobal(Reloaded, Launch.SourceKey));
	Reloaded.Mails.Reset();
	TestFalse(TEXT("claiming the mail cannot redeliver it"), FMailboxRules::CanReceiveGlobal(Reloaded, Launch.SourceKey));
	FMailboxRules::PurgeExpired(MailboxSave, 2000);
	TestFalse(TEXT("expiry cannot redeliver the launch gift"), FMailboxRules::CanReceiveGlobal(MailboxSave, Launch.SourceKey));

	for (int Pending = 0; Pending < 2; ++Pending)
	{
		for (int Splash = 0; Splash < 2; ++Splash)
		{
			for (int Idle = 0; Idle < 2; ++Idle)
			{
				TestEqual(TEXT("arrival waits for closed clear splash and ready idle city"),
					FLaunchGiftRules::ShouldShowToast(Pending != 0, Splash != 0, Idle != 0),
					Pending != 0 && Splash == 0 && Idle != 0);
			}
		}
	}

	bool bPending = true;
	int Toasts = 0;
	for (int Refresh = 0; Refresh < 3; ++Refresh)
	{
		if (FLaunchGiftRules::ShouldShowToast(bPending, false, true))
		{
			++Toasts;
			bPending = false;
		}
	}
	TestEqual(TEXT("one actual arrival gives one toast across refreshes"), Toasts, 1);
	return true;
}

#endif
