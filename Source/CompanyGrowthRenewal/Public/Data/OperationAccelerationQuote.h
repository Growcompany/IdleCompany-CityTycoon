#pragma once

#include "CoreMinimal.h"

struct FOperationAccelerationQuote
{
	int32 BuildingID = INDEX_NONE;
	FGuid OperationId;
	int32 Revision = 0;
	double ElapsedSeconds = 0.0;
	double RemainingSeconds = 0.0;
	double SecondsToAdvance = 0.0;
	int32 TicketsRequired = 0;
	int32 TicketsOwned = 0;
	int64 Payout = 0;
	FText ProjectName;
	FText TicketName;
	FText Error;
	bool bCanUse = false;
	bool bCompletesOperation = false;
};
