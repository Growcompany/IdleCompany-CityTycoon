#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "AccelerationTicketTable.generated.h"

class UTexture2D;

USTRUCT(BlueprintType)
struct FAccelerationTicketTable : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	double SecondsPerTicket = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TSoftObjectPtr<UTexture2D> Icon;
};
