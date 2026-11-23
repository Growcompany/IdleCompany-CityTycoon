#include "Enum/ItemType.h"
#include "Core/CGGameInstance.h"
#include "Manager/TableManagerSubsystem.h"

FText GetAccelerationTicketDisplayName()
{
	UCGGameInstance* GameInstance = UCGGameInstance::GetInstance();
	const UTableManagerSubsystem* Tables = GameInstance ? GameInstance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	FAccelerationTicketTable Ticket;
	return Tables && Tables->GetAccelerationTicket(Ticket) ? Ticket.DisplayName : FText::GetEmpty();
}
