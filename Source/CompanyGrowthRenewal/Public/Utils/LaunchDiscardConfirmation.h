#pragma once

#include "CoreMinimal.h"

struct FLaunchDiscardConfirmation
{
	uint32 BeginRequest()
	{
		bPending = true;
		return ++Revision;
	}

	bool Resolve(uint32 RequestId, bool bConfirmed)
	{
		if (!bPending || RequestId != Revision) return false;
		bPending = false;
		return bConfirmed;
	}

	void Reset()
	{
		bPending = false;
	}

private:
	uint32 Revision = 0;
	bool bPending = false;
};
